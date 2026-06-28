// =============================================================================
// TrafficGeneratorUDP.ned
//
// Used in CampusNetwork with INET Router (RIP/OSPF).
// Runs as a StandardHost app via socketIn/socketOut.
// Sends inet::Packet via UdpSocket. INET stack handles routing.
// =============================================================================

package campusNetwork;

simple TrafficGeneratorUDP like inet.applications.contract.IApp
{
    parameters:
        string trafficProfile = default("CBR");
        int    packetSize     = default(512);
        double sendInterval @unit(s) = default(1s);
        int    burstCount    = default(10);
        double burstGap @unit(s)     = default(1s);
        string srcAddress    = default("");
        string destAddress   = default("");
        double startTime @unit(s)    = default(25s);
        double stopTime  @unit(s)    = default(145s);
        int    destPort      = default(5000);
        int    localPort     = default(5000);
        // expectedPackets: set on receiver to compute PDR = rcvd/expected.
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
        input  socketIn  @labels(ITransportPacket/up);
        output socketOut @labels(ITransportPacket/down);
}
