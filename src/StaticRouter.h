#ifndef STATICROUTER_H
#define STATICROUTER_H

#include <omnetpp.h>
#include <omnetpp/cdataratechannel.h>
#include <deque>
#include <vector>
#include <string>
#include <cstdint>

using namespace omnetpp;

// One entry in the static forwarding table.
struct RouteEntry {
    uint32_t destNetwork;   // network address (masked)
    uint32_t subnetMask;    // subnet mask
    int      prefixLen;     // prefix length (used for LPM tie-breaking)
    int      outPort;       // index into pppg[] gate vector
};

class StaticRouter : public cSimpleModule
{
  private:
    // ---------- Parameters --------------------------------------------------
    std::string             routerName;
    std::string             ipAddress;
    uint32_t                ipAddrUint = 0;   // parsed form of ipAddress
    int                     numPorts;

    // ---------- Forwarding table --------------------------------------------
    std::vector<RouteEntry> forwardingTable;

    // ---------- Statistics signals ------------------------------------------
    simsignal_t pktsForwardedSig;
    simsignal_t pktsDroppedSig;           // total drops (all reasons)
    simsignal_t pktsDroppedNoRouteSig;    // drops: no matching route
    simsignal_t pktsDroppedLinkDownSig;   // drops: output link physically down
    std::vector<simsignal_t> linkUtilSignals;

    // ---------- Per-port accounting -----------------------------------------
    std::vector<long>                    bytesForwardedByPort;
    std::vector<std::deque<cPacket *>>   outputQueues;
    std::vector<cMessage *>              txDoneTimers;

    // ---------- Timers ------------------------------------------------------
    cMessage *utilTimer   = nullptr;
    simtime_t lastUtilTime;

    // ---------- Failure-window drop tracking --------------------------------
    // Failure window is defined by the scenario: t=60s..120s.
    // We read these as parameters so the module stays generic.
    simtime_t failureStart = 60.0;    // seconds – matches failure.xml
    simtime_t failureEnd   = 120.0;
    long      failWindowDrops = 0;    // counter for report
    long      totalPktsForwarded = 0; // lifetime total — recorded in finish()
    long      totalPktsDropped   = 0;

    // ---------- Helpers -----------------------------------------------------
    uint32_t    ipToUint32(const std::string &ip);
    uint32_t    prefixToMask(int prefixLen);
    int         longestPrefixMatch(uint32_t destIP);
    void        parseRouteTable(const std::string &s);
    void        enqueuePacket(cPacket *pkt, int outPort);
    void        tryTransmit(int outPort);
    void        dropQueuedPackets(int outPort, bool linkDownReason);
    bool        inFailureWindow() const;

  protected:
    virtual ~StaticRouter();
    virtual void initialize()                   override;
    virtual void handleMessage(cMessage *msg)   override;
    virtual void finish()                       override;
};

#endif // STATICROUTER_H
