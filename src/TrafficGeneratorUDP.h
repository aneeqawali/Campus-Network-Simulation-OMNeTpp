#ifndef TRAFFICGENERATORUDP_H
#define TRAFFICGENERATORUDP_H

#include <omnetpp.h>
#include <string>

#include "inet/common/InitStages.h"
#include "inet/common/packet/Packet.h"
#include "inet/common/packet/chunk/ByteCountChunk.h"
#include "inet/networklayer/common/L3Address.h"
#include "inet/networklayer/common/L3AddressResolver.h"
#include "inet/transportlayer/contract/udp/UdpSocket.h"

using namespace omnetpp;
using namespace inet;

// =============================================================================
// TrafficGeneratorUDP
// Used in CampusNetwork (StandardHost). Sends via UdpSocket.
// INET stack handles IPv4 routing for RIP/OSPF scenarios.
// =============================================================================
class TrafficGeneratorUDP : public cSimpleModule, public UdpSocket::ICallback
{
  private:
    std::string trafficProfile;
    int         packetSize  = 512;
    simtime_t   sendInterval;
    int         burstCount  = 10;
    simtime_t   burstGap;
    std::string srcAddress;
    std::string destAddress;
    simtime_t   startTime;
    simtime_t   stopTime;
    int         destPort    = 5000;
    int         localPort   = 5000;
    int         expectedPackets = 0;  // for receiver PDR: rcvd/expected

    int       seqNum    = 0;
    int       burstSent = 0;
    int       rcvdCount = 0;
    cMessage *sendTimer = nullptr;

    UdpSocket socket;

    simsignal_t packetSentSignal;
    simsignal_t packetReceivedSignal;
    simsignal_t endToEndDelaySignal;

    void sendPacket();
    void scheduleNext();

    virtual void socketDataArrived(UdpSocket *s, inet::Packet *pkt) override;
    virtual void socketErrorArrived(UdpSocket *s, Indication *ind) override;
    virtual void socketClosed(UdpSocket *s) override {}

  protected:
    virtual ~TrafficGeneratorUDP();
    virtual int  numInitStages() const override { return NUM_INIT_STAGES; }
    virtual void initialize(int stage) override;
    virtual void handleMessage(cMessage *msg) override;
    virtual void finish() override;
};

#endif
