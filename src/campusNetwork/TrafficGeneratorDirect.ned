// =============================================================================
// TrafficGeneratorDirect.ned
//
// Used in CampusNetworkStatic with StaticRouter.
// Sends plain cPacket directly via pppg[].
// StaticRouter reads destAddr cMsgPar for LPM forwarding.
// Zero INET dependency.
// =============================================================================

package campusNetwork;

simple TrafficGeneratorDirect
{
    parameters:
        string trafficProfile = default("CBR");
        int    packetSize     = default(512);
        double sendInterval @unit(s) = default(1s);
        int    burstCount    = default(10);
        double burstGap @unit(s)     = default(1s);
        string srcAddress    = default("");
        string destAddress   = default("");
        double startTime @unit(s)    = default(10s);
        double stopTime  @unit(s)    = default(145s);
        // expectedPackets: set on receiver (appServer) to compute PDR = rcvd/expected.
        // = numSenders * packetsPerSender. Leave 0 to skip PDR computation.
        int    expectedPackets = default(0);

        @display("i=block/source");

        @signal[packetSent](type=long);
        @signal[packetReceived](type=long);
        @signal[endToEndDelay](type=simtime_t);

        @statistic[packetSent](title="Packets sent";
            source=packetSent; record=count,sum,vector; interpolationmode=none);
        @statistic[packetReceived](title="Packets received";
            source=packetReceived; record=count,sum,vector; interpolationmode=none);
        @statistic[endToEndDelay](title="End-to-end delay";
            source=endToEndDelay; record=mean,max,percentile(95),vector; interpolationmode=none);

    gates:
        inout pppg[];
}
