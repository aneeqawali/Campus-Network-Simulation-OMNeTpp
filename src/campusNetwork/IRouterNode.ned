// =============================================================================
// IRouterNode.ned  –  Minimal router interface
//
// Requires only pppg[] gates. Both StaticRouter and InetCampusRouter
// implement this interface, enabling parametric typename override in
// omnetpp.ini to switch between Static and RIP/OSPF scenarios.
// =============================================================================

package campusNetwork;

moduleinterface IRouterNode
{
    gates:
        inout pppg[];
}
