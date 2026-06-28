#include "TrafficGeneratorUDP.h"
#include "inet/common/packet/chunk/ByteCountChunk.h"
#include "inet/networklayer/common/L3AddressResolver.h"

Define_Module(TrafficGeneratorUDP);

TrafficGeneratorUDP::~TrafficGeneratorUDP()
{
    cancelAndDelete(sendTimer);
}

void TrafficGeneratorUDP::initialize(int stage)
{
    if (stage == INITSTAGE_LOCAL) {
        trafficProfile = par("trafficProfile").stdstringValue();
        packetSize     = par("packetSize").intValue();
        sendInterval   = par("sendInterval").doubleValue();
        burstCount     = par("burstCount").intValue();
        burstGap       = par("burstGap").doubleValue();
        srcAddress     = par("srcAddress").stdstringValue();
        destAddress    = par("destAddress").stdstringValue();
        startTime      = par("startTime").doubleValue();
        stopTime       = par("stopTime").doubleValue();
        destPort       = par("destPort").intValue();
        localPort      = par("localPort").intValue();
        expectedPackets = par("expectedPackets").intValue();

        for (char &c : trafficProfile)
            c = (char)toupper((unsigned char)c);

        if (trafficProfile != "CBR" && trafficProfile != "BURSTY")
            throw cRuntimeError("[TGU] Invalid trafficProfile '%s'", trafficProfile.c_str());

        packetSentSignal     = registerSignal("packetSent");
        packetReceivedSignal = registerSignal("packetReceived");
        endToEndDelaySignal  = registerSignal("endToEndDelay");

        sendTimer = new cMessage("sendTimer");
    }
    else if (stage == INITSTAGE_TRANSPORT_LAYER) {
        socket.setOutputGate(gate("socketOut"));
        socket.setCallback(this);
        socket.bind(localPort);
        EV_INFO << "[TGU:" << srcAddress << "] socket bound port=" << localPort << endl;
    }
    else if (stage == INITSTAGE_APPLICATION_LAYER) {
        if (!srcAddress.empty() && !destAddress.empty() && startTime < stopTime) {
            scheduleAt(startTime, sendTimer);
            EV_INFO << "[TGU:" << srcAddress << "] SENDER dest=" << destAddress
                    << " start=" << startTime << endl;
        } else {
            EV_INFO << "[TGU:" << srcAddress << "] RECEIVER-ONLY" << endl;
        }
    }
}

void TrafficGeneratorUDP::sendPacket()
{
    if (srcAddress.empty() || destAddress.empty()) return;

    auto payload = makeShared<ByteCountChunk>(B(packetSize));
    auto pkt = new inet::Packet("TGPacket");
    pkt->insertAtBack(payload);
    pkt->addPar("seqNum")   = seqNum;
    pkt->addPar("srcAddr")  = srcAddress.c_str();
    pkt->addPar("destAddr") = destAddress.c_str();
    pkt->addPar("sendTime") = simTime().dbl();

    EV_INFO << "[TGU:" << srcAddress << "] SENT seq=" << seqNum
            << " dest=" << destAddress << " t=" << simTime() << endl;

    emit(packetSentSignal, (long)packetSize);

    L3Address dest;
    if (!L3AddressResolver().tryResolve(destAddress.c_str(), dest,
            L3AddressResolver::ADDR_IPv4)) {
        try { dest = L3Address(Ipv4Address(destAddress.c_str())); }
        catch (...) {
            EV_WARN << "[TGU] Cannot resolve '" << destAddress << "'" << endl;
            delete pkt; return;
        }
    }
    if (dest.isUnspecified()) { delete pkt; return; }

    socket.sendTo(pkt, dest, destPort);
    seqNum++;
    if (trafficProfile == "BURSTY") burstSent++;
}

void TrafficGeneratorUDP::scheduleNext()
{
    if (simTime() >= stopTime) return;
    if (trafficProfile == "CBR") {
        scheduleAt(simTime() + sendInterval, sendTimer);
    } else {
        if (burstSent < burstCount)
            scheduleAt(simTime() + SimTime(100, SIMTIME_US), sendTimer);
        else { burstSent = 0; scheduleAt(simTime() + burstGap, sendTimer); }
    }
}

void TrafficGeneratorUDP::handleMessage(cMessage *msg)
{
    if (msg == sendTimer) {
        if (simTime() >= stopTime) return;
        sendPacket();
        scheduleNext();
        return;
    }
    socket.processMessage(msg);
}

void TrafficGeneratorUDP::socketDataArrived(UdpSocket *s, inet::Packet *pkt)
{
    simtime_t delay = pkt->hasPar("sendTime")
        ? simTime() - pkt->par("sendTime").doubleValue()
        : simTime() - pkt->getCreationTime();
    rcvdCount++;
    EV_INFO << "[TGU:" << srcAddress << "] RECV seq="
            << (pkt->hasPar("seqNum") ? (int)pkt->par("seqNum").longValue() : -1)
            << " delay=" << delay << "s" << endl;
    emit(packetReceivedSignal, (long)pkt->getByteLength());
    emit(endToEndDelaySignal, delay);
    delete pkt;
}

void TrafficGeneratorUDP::socketErrorArrived(UdpSocket *s, Indication *ind)
{
    EV_WARN << "[TGU] UDP error" << endl;
    delete ind;
}

void TrafficGeneratorUDP::finish()
{
    // PDR is only meaningful for senders (seqNum > 0).
    // Receive-only nodes (servers) report rcvd count but no PDR ratio.
    if (seqNum > 0) {
        double pdr = 100.0 * rcvdCount / seqNum;
        EV_INFO << "[TGU:" << srcAddress << "] FINISH sent=" << seqNum
                << " rcvd=" << rcvdCount << " PDR=" << pdr << "%" << endl;
        recordScalar("totalPacketsSent",        (double)seqNum);
        recordScalar("totalPacketsReceived",    (double)rcvdCount);
        recordScalar("packetDeliveryRatio_pct", pdr);
    } else {
        // Receive-only node: compute PDR against expectedPackets if set
        double pdr = (expectedPackets > 0)
            ? 100.0 * rcvdCount / expectedPackets
            : -1.0;
        if (expectedPackets > 0)
            EV_INFO << "[TGU:" << srcAddress << "] FINISH (receiver)"
                    << " rcvd=" << rcvdCount
                    << " expected=" << expectedPackets
                    << " PDR=" << pdr << "%" << endl;
        else
            EV_INFO << "[TGU:" << srcAddress << "] FINISH (receiver)"
                    << " rcvd=" << rcvdCount << endl;
        recordScalar("totalPacketsSent",        0.0);
        recordScalar("totalPacketsReceived",    (double)rcvdCount);
        recordScalar("packetDeliveryRatio_pct", pdr);
    }
}
