#include "TrafficGeneratorDirect.h"

Define_Module(TrafficGeneratorDirect);

TrafficGeneratorDirect::~TrafficGeneratorDirect()
{
    cancelAndDelete(sendTimer);
}

void TrafficGeneratorDirect::initialize()
{
    trafficProfile = par("trafficProfile").stdstringValue();
    packetSize     = par("packetSize").intValue();
    sendInterval   = par("sendInterval").doubleValue();
    burstCount     = par("burstCount").intValue();
    burstGap       = par("burstGap").doubleValue();
    srcAddress     = par("srcAddress").stdstringValue();
    destAddress    = par("destAddress").stdstringValue();
    startTime      = par("startTime").doubleValue();
    stopTime       = par("stopTime").doubleValue();
    expectedPackets = par("expectedPackets").intValue();

    for (char &c : trafficProfile)
        c = (char)toupper((unsigned char)c);

    if (trafficProfile != "CBR" && trafficProfile != "BURSTY")
        throw cRuntimeError("[TGD] Invalid trafficProfile '%s'", trafficProfile.c_str());

    packetSentSignal     = registerSignal("packetSent");
    packetReceivedSignal = registerSignal("packetReceived");
    endToEndDelaySignal  = registerSignal("endToEndDelay");

    sendTimer = new cMessage("sendTimer");

    if (!srcAddress.empty() && !destAddress.empty() && startTime < stopTime) {
        scheduleAt(startTime, sendTimer);
        EV_INFO << "[TGD:" << srcAddress << "] SENDER profile=" << trafficProfile
                << " dest=" << destAddress << endl;
    } else {
        EV_INFO << "[TGD:" << srcAddress << "] RECEIVER-ONLY" << endl;
    }
}

void TrafficGeneratorDirect::sendPacket()
{
    if (srcAddress.empty() || destAddress.empty()) return;

    cPacket *pkt = new cPacket("TGPacket");
    pkt->setByteLength(packetSize);
    pkt->setTimestamp(simTime());
    pkt->setKind(99);
    pkt->addPar("seqNum")   = seqNum;
    pkt->addPar("srcAddr")  = srcAddress.c_str();
    pkt->addPar("destAddr") = destAddress.c_str();
    pkt->addPar("sendTime") = simTime().dbl();

    EV_INFO << "[TGD:" << srcAddress << "] SENT seq=" << seqNum
            << " dest=" << destAddress
            << " size=" << packetSize << "B"
            << " t=" << simTime() << endl;

    emit(packetSentSignal, (long)packetSize);
    send(pkt, "pppg$o", 0);
    seqNum++;
    if (trafficProfile == "BURSTY") burstSent++;
}

bool TrafficGeneratorDirect::channelReady() const
{
    const cGate *og = gate("pppg$o", 0);
    if (!og->isConnected()) return true;
    const cDatarateChannel *ch =
        dynamic_cast<const cDatarateChannel *>(og->findTransmissionChannel());
    return !ch || ch->getTransmissionFinishTime() <= simTime();
}

void TrafficGeneratorDirect::scheduleNext()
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

void TrafficGeneratorDirect::handleMessage(cMessage *msg)
{
    if (msg == sendTimer) {
        if (simTime() >= stopTime) return;
        if (!channelReady()) {
            cGate *og = gate("pppg$o", 0);
            simtime_t f = simTime();
            if (auto *ch = dynamic_cast<cDatarateChannel *>(og->findTransmissionChannel()))
                f = ch->getTransmissionFinishTime();
            scheduleAt(f > simTime() ? f : simTime(), sendTimer);
            return;
        }
        sendPacket();
        scheduleNext();
        return;
    }

    if (cPacket *pkt = dynamic_cast<cPacket *>(msg)) {
        simtime_t delay = pkt->hasPar("sendTime")
            ? simTime() - pkt->par("sendTime").doubleValue()
            : simTime() - pkt->getTimestamp();
        rcvdCount++;
        EV_INFO << "[TGD:" << srcAddress << "] RECV seq="
                << (pkt->hasPar("seqNum") ? (int)pkt->par("seqNum").longValue() : -1)
                << " delay=" << delay << "s" << endl;
        emit(packetReceivedSignal, (long)pkt->getByteLength());
        emit(endToEndDelaySignal, delay);
        delete pkt;
        return;
    }
    delete msg;
}

void TrafficGeneratorDirect::finish()
{
    if (seqNum > 0) {
        // Sender node: PDR = packets echoed back / packets sent
        // (In Static scenario this is 0 since traffic is one-way)
        double pdr = 100.0 * rcvdCount / seqNum;
        EV_INFO << "[TGD:" << srcAddress << "] FINISH sent=" << seqNum
                << " rcvd=" << rcvdCount << " PDR=" << pdr << "%" << endl;
        recordScalar("totalPacketsSent",        (double)seqNum);
        recordScalar("totalPacketsReceived",    (double)rcvdCount);
        recordScalar("packetDeliveryRatio_pct", pdr);
    } else {
        // Receiver-only node (appServer): compute PDR against expectedPackets
        double pdr = (expectedPackets > 0)
            ? 100.0 * rcvdCount / expectedPackets
            : -1.0;
        if (expectedPackets > 0)
            EV_INFO << "[TGD:" << srcAddress << "] FINISH (receiver)"
                    << " rcvd=" << rcvdCount
                    << " expected=" << expectedPackets
                    << " PDR=" << pdr << "%" << endl;
        else
            EV_INFO << "[TGD:" << srcAddress << "] FINISH (receiver)"
                    << " rcvd=" << rcvdCount << endl;
        recordScalar("totalPacketsSent",        0.0);
        recordScalar("totalPacketsReceived",    (double)rcvdCount);
        recordScalar("packetDeliveryRatio_pct", pdr);
    }
}
