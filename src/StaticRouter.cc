#include "StaticRouter.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <stdexcept>

Define_Module(StaticRouter);


namespace {

std::string trim(const std::string &value)
{
    size_t first = 0;
    while (first < value.size() && std::isspace(static_cast<unsigned char>(value[first])))
        first++;

    size_t last = value.size();
    while (last > first && std::isspace(static_cast<unsigned char>(value[last - 1])))
        last--;

    return value.substr(first, last - first);
}

} // anonymous namespace

// ---------------------------------------------------------------------------
// Destructor
// ---------------------------------------------------------------------------
StaticRouter::~StaticRouter()
{
    if (utilTimer) {
        cancelAndDelete(utilTimer);
        utilTimer = nullptr;
    }

    for (cMessage *t : txDoneTimers) {
        if (t) cancelAndDelete(t);
    }
    txDoneTimers.clear();

    for (auto &q : outputQueues) {
        while (!q.empty()) { delete q.front(); q.pop_front(); }
    }
}

// ---------------------------------------------------------------------------
// initialize
// ---------------------------------------------------------------------------
void StaticRouter::initialize()
{
    routerName = par("routerName").stdstringValue();
    ipAddress  = par("ipAddress").stdstringValue();
    numPorts   = gateSize("pppg");  // actual size set by topology connections

    // Parse own IP so we can deliver packets addressed to this router.
    ipAddrUint = ipToUint32(ipAddress);

    // ---- Signals -----------------------------------------------------------
    pktsForwardedSig      = registerSignal("pktsForwarded");
    pktsDroppedSig        = registerSignal("pktsDropped");
    pktsDroppedNoRouteSig = registerSignal("pktsDroppedNoRoute");
    pktsDroppedLinkDownSig= registerSignal("pktsDroppedLinkDown");

    // ---- Per-port structures -----------------------------------------------
    bytesForwardedByPort.assign(numPorts, 0);
    outputQueues.resize(numPorts);
    txDoneTimers.resize(numPorts, nullptr);
    linkUtilSignals.reserve(numPorts);

    for (int port = 0; port < numPorts; port++) {
        std::string sigName   = "linkUtilPort" + std::to_string(port);
        linkUtilSignals.push_back(registerSignal(sigName.c_str()));

        std::string timerName = "txDone-" + std::to_string(port);
        txDoneTimers[port] = new cMessage(timerName.c_str());
        txDoneTimers[port]->addPar("port") = port;
    }

    failureStart = par("failureStart").doubleValue();
    failureEnd = par("failureEnd").doubleValue();

    // ---- Forwarding table --------------------------------------------------
    lastUtilTime = simTime();
    parseRouteTable(par("routeTable").stdstringValue());

    EV_INFO << "[SR:" << routerName << "] initialized"
            << "  ip=" << ipAddress
            << "  ports=" << numPorts
            << "  routes=" << forwardingTable.size() << endl;

    // ---- Utilisation timer (1-second window) --------------------------------
    utilTimer = new cMessage("utilTimer");
    scheduleAt(simTime() + 1.0, utilTimer);
}

// ---------------------------------------------------------------------------
// parseRouteTable
// ---------------------------------------------------------------------------
void StaticRouter::parseRouteTable(const std::string &routes)
{
    std::stringstream ss(routes);
    std::string entry;

    while (std::getline(ss, entry, ';')) {
        entry = trim(entry);
        if (entry.empty()) continue;

        size_t slash = entry.find('/');
        size_t comma = entry.rfind(',');

        if (slash == std::string::npos || comma == std::string::npos || comma < slash)
            throw cRuntimeError("Invalid route '%s'. Expected destNet/prefixLen,outPort",
                                entry.c_str());

        std::string netText  = trim(entry.substr(0, slash));
        int prefixLen        = std::stoi(trim(entry.substr(slash + 1, comma - slash - 1)));
        int outPort          = std::stoi(trim(entry.substr(comma + 1)));

        if (prefixLen < 0 || prefixLen > 32)
            throw cRuntimeError("Invalid prefix length %d in route '%s'",
                                prefixLen, entry.c_str());
        if (outPort < 0 || outPort >= numPorts)
            throw cRuntimeError("Port %d out of range (router %s has %d ports) in route '%s'",
                                outPort, routerName.c_str(), numPorts, entry.c_str());

        uint32_t mask = prefixToMask(prefixLen);
        RouteEntry r;
        r.destNetwork = ipToUint32(netText) & mask;
        r.subnetMask  = mask;
        r.prefixLen   = prefixLen;
        r.outPort     = outPort;
        forwardingTable.push_back(r);

        EV_INFO << "[SR:" << routerName << "] route "
                << netText << "/" << prefixLen
                << " -> pppg[" << outPort << "]" << endl;
    }
}

// ---------------------------------------------------------------------------
// inFailureWindow
// ---------------------------------------------------------------------------
bool StaticRouter::inFailureWindow() const
{
    return (simTime() >= failureStart && simTime() <= failureEnd);
}

// ---------------------------------------------------------------------------
// handleMessage
// ---------------------------------------------------------------------------
void StaticRouter::handleMessage(cMessage *msg)
{
    // ---- Self-message: txDone timer ----------------------------------------
    if (msg->isSelfMessage() && msg != utilTimer) {
        int port = (int)msg->par("port").longValue();
        cGate *outGate = gate("pppg$o", port);

        if (!outGate->isConnected()) {
            // Link went down while timer was pending — drop queued packets
            dropQueuedPackets(port, /*linkDownReason=*/true);
            return;
        }

        if (outGate->isPathOK()) {
            EV_INFO << "[SR:" << routerName << "] link restored on pppg["
                    << port << "] at t=" << simTime()
                    << " - resuming queue (depth="
                    << outputQueues[port].size() << ")" << endl;
        }
        tryTransmit(port);
        return;
    }

    // ---- Self-message: utilisation timer -----------------------------------
    if (msg == utilTimer) {
        simtime_t elapsed = simTime() - lastUtilTime;
        if (elapsed > SIMTIME_ZERO) {
            for (int port = 0; port < numPorts; port++) {
                double datarate = 100000000.0;  // default 100 Mbps
                cGate *outGate  = gate("pppg$o", port);
                if (outGate->isConnected()) {
                    if (auto *drc = dynamic_cast<cDatarateChannel *>(outGate->findTransmissionChannel()))
                        datarate = drc->getNominalDatarate();
                }
                double util = bytesForwardedByPort[port]
                              / ((datarate / 8.0) * elapsed.dbl());
                emit(linkUtilSignals[port], util);
                bytesForwardedByPort[port] = 0;
            }
        }
        lastUtilTime = simTime();
        scheduleAt(simTime() + 1.0, utilTimer);
        return;
    }

    // ---- Incoming data packet ----------------------------------------------
    cPacket *pkt = dynamic_cast<cPacket *>(msg);
    if (!pkt) {
        EV_WARN << "[SR:" << routerName << "] DROP non-packet msg='"
                << msg->getName() << "' t=" << simTime() << endl;
        emit(pktsDroppedSig, 1L);
        delete msg;
        return;
    }

    std::string srcIP  = pkt->hasPar("srcAddr")  ? std::string(pkt->par("srcAddr").stringValue())  : "unknown";
    std::string destIP = pkt->hasPar("destAddr") ? std::string(pkt->par("destAddr").stringValue()) : "";

    // ---- Missing destination -----------------------------------------------
    if (destIP.empty()) {
        EV_WARN << "[SR:" << routerName << "] DROP missing-dest"
                << " src=" << srcIP << " t=" << simTime() << endl;
        emit(pktsDroppedSig,        1L);
        emit(pktsDroppedNoRouteSig, 1L);
        if (inFailureWindow()) failWindowDrops++;
        totalPktsDropped++;
        delete pkt;
        return;
    }

    uint32_t destUint = ipToUint32(destIP);

    // ---- Deliver to self (packet addressed to this router's IP) ------------
    if (destUint == ipAddrUint) {
        EV_INFO << "[SR:" << routerName << "] DELIVER-TO-SELF"
                << " src=" << srcIP << " dest=" << destIP
                << " t=" << simTime() << endl;
        // In a pure forwarding simulation there is no upper-layer stack;
        // we simply consume and discard the packet (counts as delivered).
        delete pkt;
        return;
    }

    // ---- Longest-prefix-match lookup ---------------------------------------
    int outPort = longestPrefixMatch(destUint);

    if (outPort < 0) {
        EV_WARN << "[SR:" << routerName << "] DROP no-route"
                << " src=" << srcIP << " dest=" << destIP
                << " t=" << simTime() << endl;
        emit(pktsDroppedSig,        1L);
        emit(pktsDroppedNoRouteSig, 1L);
        if (inFailureWindow()) failWindowDrops++;
        totalPktsDropped++;
        delete pkt;
        return;
    }

    // ---- Check output link -------------------------------------------------
    cGate *outGate = gate("pppg$o", outPort);
    if (!outGate->isPathOK()) {
        EV_WARN << "[SR:" << routerName << "] DROP link-down"
                << " src=" << srcIP << " dest=" << destIP
                << " port=" << outPort
                << " failureWindow=" << (inFailureWindow() ? "YES" : "NO")
                << " t=" << simTime() << endl;
        emit(pktsDroppedSig,          1L);
        emit(pktsDroppedLinkDownSig,  1L);
        if (inFailureWindow()) failWindowDrops++;
        totalPktsDropped++;
        delete pkt;
        return;
    }

    enqueuePacket(pkt, outPort);
}

// ---------------------------------------------------------------------------
// enqueuePacket / tryTransmit
// ---------------------------------------------------------------------------
void StaticRouter::enqueuePacket(cPacket *pkt, int outPort)
{
    outputQueues[outPort].push_back(pkt);
    tryTransmit(outPort);
}

void StaticRouter::tryTransmit(int outPort)
{
    if (outputQueues[outPort].empty()) return;

    cGate *outGate = gate("pppg$o", outPort);
    if (!outGate->isPathOK()) {
        // Link just went down while packets were already queued.
        dropQueuedPackets(outPort, /*linkDownReason=*/true);
        return;
    }

    simtime_t finishTime = SIMTIME_ZERO;
    if (cDatarateChannel *ch = dynamic_cast<cDatarateChannel *>(outGate->findTransmissionChannel()))
        finishTime = ch->getTransmissionFinishTime();
    if (finishTime > simTime()) {
        // Channel still busy – schedule callback for when it finishes.
        if (!txDoneTimers[outPort]->isScheduled())
            scheduleAt(finishTime, txDoneTimers[outPort]);
        return;
    }

    cPacket *pkt = outputQueues[outPort].front();
    outputQueues[outPort].pop_front();

    std::string srcIP  = pkt->hasPar("srcAddr")  ? std::string(pkt->par("srcAddr").stringValue())  : "unknown";
    std::string destIP = pkt->hasPar("destAddr") ? std::string(pkt->par("destAddr").stringValue()) : "unknown";

    EV_INFO << "[SR:" << routerName << "] FWD"
            << " src="    << srcIP
            << " dest="   << destIP
            << " -> pppg[" << outPort << "]"
            << " qDepth=" << outputQueues[outPort].size()
            << " t="      << simTime() << endl;

    emit(pktsForwardedSig, 1L);
    bytesForwardedByPort[outPort] += pkt->getByteLength();
    totalPktsForwarded++;

    // Double-check gate is still connected before send (link may have just failed)
    if (outGate->isConnected()) {
        send(pkt, "pppg$o", outPort);
    } else {
        // Link went down between isPathOK() check and send() — drop packet
        EV_WARN << "[SR:" << routerName << "] DROP link-down-during-send"
                << " src=" << srcIP << " dest=" << destIP
                << " port=" << outPort << " t=" << simTime() << endl;
        emit(pktsDroppedSig, 1L);
        emit(pktsDroppedLinkDownSig, 1L);
        if (inFailureWindow()) failWindowDrops++;
        totalPktsDropped++;
        delete pkt;
    }

    // If more packets are waiting, arm the txDone timer again.
    if (!outputQueues[outPort].empty()) {
        simtime_t next = SIMTIME_ZERO;
        if (cDatarateChannel *ch = dynamic_cast<cDatarateChannel *>(outGate->findTransmissionChannel()))
            next = ch->getTransmissionFinishTime();
        if (next < simTime()) next = simTime();
        if (!txDoneTimers[outPort]->isScheduled())
            scheduleAt(next, txDoneTimers[outPort]);
    }
}

// ---------------------------------------------------------------------------
// dropQueuedPackets
// ---------------------------------------------------------------------------
void StaticRouter::dropQueuedPackets(int outPort, bool linkDownReason)
{
    while (!outputQueues[outPort].empty()) {
        cPacket *pkt = outputQueues[outPort].front();
        outputQueues[outPort].pop_front();

        std::string srcIP  = pkt->hasPar("srcAddr")  ? std::string(pkt->par("srcAddr").stringValue())  : "unknown";
        std::string destIP = pkt->hasPar("destAddr") ? std::string(pkt->par("destAddr").stringValue()) : "unknown";

        EV_WARN << "[SR:" << routerName << "] DROP queued-"
                << (linkDownReason ? "link-down" : "other")
                << " src=" << srcIP << " dest=" << destIP
                << " port=" << outPort
                << " failureWindow=" << (inFailureWindow() ? "YES" : "NO")
                << " t=" << simTime() << endl;

        emit(pktsDroppedSig, 1L);
        if (linkDownReason) emit(pktsDroppedLinkDownSig, 1L);
        else                emit(pktsDroppedNoRouteSig,  1L);

        if (inFailureWindow()) failWindowDrops++;
        totalPktsDropped++;
        delete pkt;
    }
}

// ---------------------------------------------------------------------------
// longestPrefixMatch
// ---------------------------------------------------------------------------
int StaticRouter::longestPrefixMatch(uint32_t destIP)
{
    int bestPort      = -1;
    int bestPrefixLen = -1;

    for (const RouteEntry &r : forwardingTable) {
        if ((destIP & r.subnetMask) == r.destNetwork && r.prefixLen > bestPrefixLen) {
            bestPrefixLen = r.prefixLen;
            bestPort      = r.outPort;
        }
    }
    return bestPort;
}

// ---------------------------------------------------------------------------
// IP / mask helpers
// ---------------------------------------------------------------------------
uint32_t StaticRouter::ipToUint32(const std::string &ip)
{
    std::stringstream ss(ip);
    std::string part;
    uint32_t result = 0;
    int octets = 0;

    while (std::getline(ss, part, '.')) {
        if (part.empty())
            throw cRuntimeError("Invalid IPv4 address '%s'", ip.c_str());
        int v = std::stoi(part);
        if (v < 0 || v > 255)
            throw cRuntimeError("Octet %d out of range in '%s'", v, ip.c_str());
        result = (result << 8) | static_cast<uint32_t>(v);
        octets++;
    }
    if (octets != 4)
        throw cRuntimeError("Invalid IPv4 address '%s' (%d octets)", ip.c_str(), octets);
    return result;
}

uint32_t StaticRouter::prefixToMask(int prefixLen)
{
    if (prefixLen == 0) return 0u;
    return 0xFFFFFFFFu << (32 - prefixLen);
}

// ---------------------------------------------------------------------------
// finish
// ---------------------------------------------------------------------------
void StaticRouter::finish()
{
    EV_INFO << "[SR:" << routerName << "] FINISH"
            << "  forwarded=" << totalPktsForwarded
            << "  dropped=" << totalPktsDropped
            << "  failure-window drops=" << failWindowDrops
            << "  (window " << failureStart << "s - " << failureEnd << "s)" << endl;

    recordScalar("totalPacketsForwarded", (double)totalPktsForwarded);
    recordScalar("totalPacketsDropped",   (double)totalPktsDropped);
    recordScalar("failureWindowDrops",    (double)failWindowDrops);
}
