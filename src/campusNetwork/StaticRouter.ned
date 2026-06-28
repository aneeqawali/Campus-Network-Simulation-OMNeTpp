// =============================================================================
// StaticRouter.ned  –  Custom static routing module
//
// A plain OMNeT++ simple module with pppg[] gates.
// Zero INET dependency — does not implement any INET interface.
//
// C++ implementation (StaticRouter.cc):
//   - No INET headers included
//   - No RoutingTable, AbstractRoute, or Ipv4Route used
//   - Forwarding table: std::vector<RouteEntry>  (plain C++ struct)
//   - Lookup: hand-written longest-prefix-match loop
//   - IP parsing: std::stringstream only
//   - Forwarding: OMNeT++ gate API (send, gate, isPathOK) only
// =============================================================================

package campusNetwork;

// IRouterNode is defined in campusnetwork.ned (same package — no import needed,
// but we reference it explicitly so the NED compiler resolves it correctly)

simple StaticRouter like campusNetwork.IRouterNode
{
    parameters:
        string routerName   = default("router");      // label for log output
        string ipAddress    = default("0.0.0.0");     // this router's own IP
        string routeTable   = default("");             // "net/prefix,port;..." entries
        double failureStart @unit(s) = default(60s);  // failure window start
        double failureEnd   @unit(s) = default(120s); // failure window end

        @display("i=abstract/router");

        @signal[pktsForwarded](type=long);
        @signal[pktsDropped](type=long);
        @signal[pktsDroppedNoRoute](type=long);
        @signal[pktsDroppedLinkDown](type=long);
        // linkUtilPort0..N are registered dynamically in C++ (one per port)
        // and recorded as vectors in the result files.

        @statistic[pktsForwarded](title="Packets forwarded";
            source=pktsForwarded; record=count,vector; interpolationmode=none);
        @statistic[pktsDropped](title="Packets dropped (all)";
            source=pktsDropped; record=count,vector; interpolationmode=none);
        @statistic[pktsDroppedNoRoute](title="Packets dropped – no route";
            source=pktsDroppedNoRoute; record=count,vector; interpolationmode=none);
        @statistic[pktsDroppedLinkDown](title="Packets dropped – link down";
            source=pktsDroppedLinkDown; record=count,vector; interpolationmode=none);

    gates:
        inout pppg[];  // bidirectional PPP gate vector; size set by connections
}
