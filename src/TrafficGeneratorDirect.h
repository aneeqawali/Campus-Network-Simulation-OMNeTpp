#ifndef TRAFFICGENERATORDIRECT_H
#define TRAFFICGENERATORDIRECT_H

#include <omnetpp.h>
#include <omnetpp/cdataratechannel.h>
#include <string>

using namespace omnetpp;

// =============================================================================
// TrafficGeneratorDirect
// Used in CampusNetworkStatic. Sends plain cPacket via pppg[].
// No INET dependency whatsoever.
// =============================================================================
class TrafficGeneratorDirect : public cSimpleModule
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
    int         expectedPackets = 0;  // for receiver PDR: rcvd/expected

    int       seqNum    = 0;
    int       burstSent = 0;
    int       rcvdCount = 0;
    cMessage *sendTimer = nullptr;

    simsignal_t packetSentSignal;
    simsignal_t packetReceivedSignal;
    simsignal_t endToEndDelaySignal;

    void sendPacket();
    void scheduleNext();
    bool channelReady() const;

  protected:
    virtual ~TrafficGeneratorDirect();
    virtual void initialize() override;
    virtual void handleMessage(cMessage *msg) override;
    virtual void finish() override;
};

#endif
