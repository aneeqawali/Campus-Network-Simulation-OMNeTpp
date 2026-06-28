// =============================================================================
// campusnetwork.ned  –  NUCES Campus Network
//
// Two network types in one file:
//   CampusNetworkStatic  — StaticRouter + TrafficHost (direct pppg[])
//   CampusNetwork        — INET Router  + StandardHost (full INET stack)
//
// TrafficGenerator works in both:
//   Static: direct pppg[] mode, sends cPacket, StaticRouter forwards by destAddr par
//   RIP/OSPF: runs as StandardHost app via socketIn/socketOut (IApp interface)
// =============================================================================

package campusNetwork;

import inet.networklayer.configurator.ipv4.Ipv4NetworkConfigurator;
import inet.node.inet.Router;
import inet.node.inet.StandardHost;
import inet.common.scenario.ScenarioManager;

// ---------------------------------------------------------------------------
// Channel definitions
// ---------------------------------------------------------------------------
channel BackboneLink extends ned.DatarateChannel
{
    datarate = 100Mbps;
    delay    = 2ms;
    per      = 0.001;
}

channel AccessLink extends ned.DatarateChannel
{
    datarate = 10Mbps;
    delay    = 1ms;
}

channel ServerLink extends ned.DatarateChannel
{
    datarate = 100Mbps;
    delay    = 1ms;
}

// ---------------------------------------------------------------------------
// TrafficHost — used ONLY in CampusNetworkStatic
// Plain pppg[] connection to StaticRouter. No INET stack.
// ---------------------------------------------------------------------------
module TrafficHost
{
    parameters:
        string srcAddress  = default("");
        string destAddress = default("");
        @display("i=device/pc");

    gates:
        inout pppg[];

    submodules:
        tg: TrafficGeneratorDirect {
            srcAddress  = default(parent.srcAddress);
            destAddress = default(parent.destAddress);
            @display("p=100,100");
        }

    connections allowunconnected:
        tg.pppg$o++ --> pppg$o++;
        tg.pppg$i++ <-- pppg$i++;
}

// ===========================================================================
// CampusNetworkStatic — Static routing scenario
// ===========================================================================
network CampusNetworkStatic
{
    parameters:
        @display("bgb=900,700");

    submodules:
        configurator: Ipv4NetworkConfigurator { @display("p=50,50"); }
        scenarioManager: ScenarioManager      { @display("p=50,120"); }

        coreRouter:  StaticRouter { @display("p=450,350;i=abstract/router"); }
        seRouter:    StaticRouter { @display("p=200,200;i=abstract/router"); }
        eeRouter:    StaticRouter { @display("p=700,200;i=abstract/router"); }
        bbaRouter:   StaticRouter { @display("p=200,500;i=abstract/router"); }
        adminRouter: StaticRouter { @display("p=700,500;i=abstract/router"); }

        dnsServer: TrafficHost { @display("p=550,350;i=device/server"); }
        appServer: TrafficHost { @display("p=350,350;i=device/server"); }

        seHost1:  TrafficHost { @display("p=50,100;i=device/pc"); }
        seHost2:  TrafficHost { @display("p=50,200;i=device/pc"); }
        seHost3:  TrafficHost { @display("p=50,300;i=device/pc"); }
        eeHost1:  TrafficHost { @display("p=850,100;i=device/pc"); }
        eeHost2:  TrafficHost { @display("p=850,200;i=device/pc"); }
        eeHost3:  TrafficHost { @display("p=850,300;i=device/pc"); }
        bbaHost1: TrafficHost { @display("p=50,450;i=device/pc"); }
        bbaHost2: TrafficHost { @display("p=50,550;i=device/pc"); }
        bbaHost3: TrafficHost { @display("p=50,650;i=device/pc"); }
        adminHost1: TrafficHost { @display("p=850,450;i=device/pc"); }
        adminHost2: TrafficHost { @display("p=850,550;i=device/pc"); }
        adminHost3: TrafficHost { @display("p=850,650;i=device/pc"); }

    connections:
        seRouter.pppg++    <--> BackboneLink <--> coreRouter.pppg++;
        eeRouter.pppg++    <--> BackboneLink <--> coreRouter.pppg++;
        bbaRouter.pppg++   <--> BackboneLink <--> coreRouter.pppg++;
        adminRouter.pppg++ <--> BackboneLink <--> coreRouter.pppg++;
        dnsServer.pppg++   <--> ServerLink   <--> coreRouter.pppg++;
        appServer.pppg++   <--> ServerLink   <--> coreRouter.pppg++;
        seHost1.pppg++  <--> AccessLink <--> seRouter.pppg++;
        seHost2.pppg++  <--> AccessLink <--> seRouter.pppg++;
        seHost3.pppg++  <--> AccessLink <--> seRouter.pppg++;
        eeHost1.pppg++  <--> AccessLink <--> eeRouter.pppg++;
        eeHost2.pppg++  <--> AccessLink <--> eeRouter.pppg++;
        eeHost3.pppg++  <--> AccessLink <--> eeRouter.pppg++;
        bbaHost1.pppg++ <--> AccessLink <--> bbaRouter.pppg++;
        bbaHost2.pppg++ <--> AccessLink <--> bbaRouter.pppg++;
        bbaHost3.pppg++ <--> AccessLink <--> bbaRouter.pppg++;
        adminHost1.pppg++ <--> AccessLink <--> adminRouter.pppg++;
        adminHost2.pppg++ <--> AccessLink <--> adminRouter.pppg++;
        adminHost3.pppg++ <--> AccessLink <--> adminRouter.pppg++;
}

// ===========================================================================
// CampusNetwork — RIP and OSPF scenarios
//
// Hosts are StandardHost. TrafficGenerator runs as app[0] (IApp interface).
// TrafficGenerator uses socketIn/socketOut in UDP mode automatically.
// ===========================================================================
network CampusNetwork
{
    parameters:
        @display("bgb=900,700");

    submodules:
        configurator: Ipv4NetworkConfigurator { @display("p=50,50"); }
        scenarioManager: ScenarioManager      { @display("p=50,120"); }

        coreRouter:  Router { @display("p=450,350;i=abstract/router"); }
        seRouter:    Router { @display("p=200,200;i=abstract/router"); }
        eeRouter:    Router { @display("p=700,200;i=abstract/router"); }
        bbaRouter:   Router { @display("p=200,500;i=abstract/router"); }
        adminRouter: Router { @display("p=700,500;i=abstract/router"); }

        dnsServer:  StandardHost { @display("p=550,350;i=device/server"); }
        appServer:  StandardHost { @display("p=350,350;i=device/server"); }

        seHost1:  StandardHost { @display("p=50,100;i=device/pc"); }
        seHost2:  StandardHost { @display("p=50,200;i=device/pc"); }
        seHost3:  StandardHost { @display("p=50,300;i=device/pc"); }
        eeHost1:  StandardHost { @display("p=850,100;i=device/pc"); }
        eeHost2:  StandardHost { @display("p=850,200;i=device/pc"); }
        eeHost3:  StandardHost { @display("p=850,300;i=device/pc"); }
        bbaHost1: StandardHost { @display("p=50,450;i=device/pc"); }
        bbaHost2: StandardHost { @display("p=50,550;i=device/pc"); }
        bbaHost3: StandardHost { @display("p=50,650;i=device/pc"); }
        adminHost1: StandardHost { @display("p=850,450;i=device/pc"); }
        adminHost2: StandardHost { @display("p=850,550;i=device/pc"); }
        adminHost3: StandardHost { @display("p=850,650;i=device/pc"); }

    connections:
        seRouter.pppg++    <--> BackboneLink <--> coreRouter.pppg++;
        eeRouter.pppg++    <--> BackboneLink <--> coreRouter.pppg++;
        bbaRouter.pppg++   <--> BackboneLink <--> coreRouter.pppg++;
        adminRouter.pppg++ <--> BackboneLink <--> coreRouter.pppg++;
        dnsServer.pppg++   <--> ServerLink   <--> coreRouter.pppg++;
        appServer.pppg++   <--> ServerLink   <--> coreRouter.pppg++;
        seHost1.pppg++  <--> AccessLink <--> seRouter.pppg++;
        seHost2.pppg++  <--> AccessLink <--> seRouter.pppg++;
        seHost3.pppg++  <--> AccessLink <--> seRouter.pppg++;
        eeHost1.pppg++  <--> AccessLink <--> eeRouter.pppg++;
        eeHost2.pppg++  <--> AccessLink <--> eeRouter.pppg++;
        eeHost3.pppg++  <--> AccessLink <--> eeRouter.pppg++;
        bbaHost1.pppg++ <--> AccessLink <--> bbaRouter.pppg++;
        bbaHost2.pppg++ <--> AccessLink <--> bbaRouter.pppg++;
        bbaHost3.pppg++ <--> AccessLink <--> bbaRouter.pppg++;
        adminHost1.pppg++ <--> AccessLink <--> adminRouter.pppg++;
        adminHost2.pppg++ <--> AccessLink <--> adminRouter.pppg++;
        adminHost3.pppg++ <--> AccessLink <--> adminRouter.pppg++;
}
