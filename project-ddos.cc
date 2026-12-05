#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/internet-module.h"
#include "ns3/point-to-point-module.h"
#include "ns3/applications-module.h"
#include "ns3/ipv4-global-routing-helper.h"
#include "ns3/flow-monitor-module.h"
#include "ns3/traffic-control-module.h"
#include <sstream>
#include <fstream>

using namespace ns3;

// Logs received packet timestamps and sizes to a CSV file
void LogRx (std::ofstream *outFile, Ptr<const Packet> p, const Address &addr)
{
  *outFile << Simulator::Now ().GetSeconds () << "," << p->GetSize () << "\n";
}

int main (int argc, char *argv[])
{
  
  std::string attackRate = "50Mbps"; 
  uint32_t run = 1;                  

  CommandLine cmd (__FILE__);
  cmd.AddValue ("attackRate", "Attacker UDP data rate (e.g., 0Mbps, 5Mbps, 10Mbps, 50Mbps)", attackRate);
  cmd.AddValue ("run", "Simulation run number", run);
  cmd.Parse (argc, argv);

  RngSeedManager::SetSeed (1);
  RngSeedManager::SetRun (run);

  // Create 5 nodes: Attacker, UDP user, TCP user, Router, Server
  NodeContainer nodes;
  nodes.Create (5);

  Ptr<Node> attacker = nodes.Get (0);
  Ptr<Node> userUdp  = nodes.Get (1);
  Ptr<Node> userTcp  = nodes.Get (2);
  Ptr<Node> router   = nodes.Get (3);
  Ptr<Node> server   = nodes.Get (4);

  // Configure access links (10 Mbps) and bottleneck link (1 Mbps)
  PointToPointHelper fastLink;
  fastLink.SetDeviceAttribute ("DataRate", StringValue ("10Mbps"));
  fastLink.SetChannelAttribute ("Delay", StringValue ("2ms"));

  PointToPointHelper bottleneckLink;
  bottleneckLink.SetDeviceAttribute ("DataRate", StringValue ("1Mbps"));
  bottleneckLink.SetChannelAttribute ("Delay", StringValue ("10ms"));
  bottleneckLink.SetQueue ("ns3::DropTailQueue", "MaxSize", StringValue ("10p"));

  NetDeviceContainer devAttacker = fastLink.Install (attacker, router);
  NetDeviceContainer devUserUdp  = fastLink.Install (userUdp, router);
  NetDeviceContainer devUserTcp  = fastLink.Install (userTcp, router);
  NetDeviceContainer devServer   = bottleneckLink.Install (router, server);

  
  InternetStackHelper stack;
  stack.Install (nodes);

  Ipv4AddressHelper address;
  address.SetBase ("10.1.1.0", "255.255.255.0");
  Ipv4InterfaceContainer ifAttacker = address.Assign (devAttacker);

  address.SetBase ("10.1.2.0", "255.255.255.0");
  Ipv4InterfaceContainer ifUserUdp = address.Assign (devUserUdp);

  address.SetBase ("10.1.3.0", "255.255.255.0");
  Ipv4InterfaceContainer ifUserTcp = address.Assign (devUserTcp);

  address.SetBase ("10.1.4.0", "255.255.255.0");
  Ipv4InterfaceContainer ifServer = address.Assign (devServer);

  
  TrafficControlHelper tch;
  tch.Uninstall (devServer);
  tch.SetRootQueueDisc ("ns3::FifoQueueDisc", "MaxSize", StringValue ("10p"));
  tch.Install (devServer);

  // Configure PacketSinks on the server (0 to 300 seconds)
  uint16_t attackerPort = 8080;
  uint16_t userTcpPort  = 8081;
  uint16_t userUdpPort  = 8082;

  PacketSinkHelper attackerSink ("ns3::UdpSocketFactory", InetSocketAddress (Ipv4Address::GetAny (), attackerPort));
  ApplicationContainer serverAttackerApp = attackerSink.Install (server);
  serverAttackerApp.Start (Seconds (0.0));
  serverAttackerApp.Stop (Seconds (300.0));

  PacketSinkHelper userUdpSink ("ns3::UdpSocketFactory", InetSocketAddress (Ipv4Address::GetAny (), userUdpPort));
  ApplicationContainer serverUserUdpApp = userUdpSink.Install (server);
  serverUserUdpApp.Start (Seconds (0.0));
  serverUserUdpApp.Stop (Seconds (300.0));

  PacketSinkHelper userTcpSink ("ns3::TcpSocketFactory", InetSocketAddress (Ipv4Address::GetAny (), userTcpPort));
  ApplicationContainer serverUserTcpApp = userTcpSink.Install (server);
  serverUserTcpApp.Start (Seconds (0.0));
  serverUserTcpApp.Stop (Seconds (300.0));

  // Prepare CSV files for throughput logging
  std::ofstream tcpFile ("tcp_throughput.csv");
  tcpFile << "Time,PacketSize\n";
  std::ofstream udpFile ("udp_throughput.csv");
  udpFile << "Time,PacketSize\n";
  std::ofstream attFile ("attacker_throughput.csv");
  attFile << "Time,PacketSize\n";

  Ptr<PacketSink> tcpSinkApp = DynamicCast<PacketSink> (serverUserTcpApp.Get (0));
  tcpSinkApp->TraceConnectWithoutContext ("Rx", MakeBoundCallback (&LogRx, &tcpFile));

  Ptr<PacketSink> udpSinkApp = DynamicCast<PacketSink> (serverUserUdpApp.Get (0));
  udpSinkApp->TraceConnectWithoutContext ("Rx", MakeBoundCallback (&LogRx, &udpFile));

  Ptr<PacketSink> attSinkApp = DynamicCast<PacketSink> (serverAttackerApp.Get (0));
  attSinkApp->TraceConnectWithoutContext ("Rx", MakeBoundCallback (&LogRx, &attFile));

  // Random start time (0 to 1 second) to create statistical variation across runs
  Ptr<UniformRandomVariable> jitter = CreateObject<UniformRandomVariable> ();
  jitter->SetAttribute ("Min", DoubleValue (0.0));
  jitter->SetAttribute ("Max", DoubleValue (1.0));

  // Attacker (UDP, constant bit rate, active 60.0 to 240.0 s)
  if (attackRate != "0Mbps")
    {
      OnOffHelper attackerApp ("ns3::UdpSocketFactory", InetSocketAddress (ifServer.GetAddress (1), attackerPort));
      attackerApp.SetAttribute ("DataRate", StringValue (attackRate));
      attackerApp.SetAttribute ("PacketSize", UintegerValue (1024));
      attackerApp.SetAttribute ("OnTime", StringValue ("ns3::ConstantRandomVariable[Constant=1]"));
      attackerApp.SetAttribute ("OffTime", StringValue ("ns3::ConstantRandomVariable[Constant=0]"));
      attackerApp.SetAttribute ("MaxBytes", UintegerValue (0));
      ApplicationContainer app1 = attackerApp.Install (attacker);
      app1.Start (Seconds (60.0 + jitter->GetValue ()));
      app1.Stop (Seconds (240.0));
    }

  // Legitimate UDP user (400 kbps constant bit rate, active 10.0 to 290.0 s)
  OnOffHelper udpClientApp ("ns3::UdpSocketFactory", InetSocketAddress (ifServer.GetAddress (1), userUdpPort));
  udpClientApp.SetAttribute ("DataRate", StringValue ("400kb/s"));
  udpClientApp.SetAttribute ("PacketSize", UintegerValue (512));
  udpClientApp.SetAttribute ("OnTime", StringValue ("ns3::ConstantRandomVariable[Constant=1]"));
  udpClientApp.SetAttribute ("OffTime", StringValue ("ns3::ConstantRandomVariable[Constant=0]"));
  udpClientApp.SetAttribute ("MaxBytes", UintegerValue (0));
  ApplicationContainer app2 = udpClientApp.Install (userUdp);
  app2.Start (Seconds (10.0 + jitter->GetValue ()));
  app2.Stop (Seconds (290.0));

  // Legitimate TCP user (400 kbps constant bit rate, active 10.0 to 290.0 s)
  OnOffHelper tcpClientApp ("ns3::TcpSocketFactory", InetSocketAddress (ifServer.GetAddress (1), userTcpPort));
  tcpClientApp.SetAttribute ("DataRate", StringValue ("400kb/s"));
  tcpClientApp.SetAttribute ("PacketSize", UintegerValue (512));
  tcpClientApp.SetAttribute ("OnTime", StringValue ("ns3::ConstantRandomVariable[Constant=1]"));
  tcpClientApp.SetAttribute ("OffTime", StringValue ("ns3::ConstantRandomVariable[Constant=0]"));
  tcpClientApp.SetAttribute ("MaxBytes", UintegerValue (0));
  ApplicationContainer app3 = tcpClientApp.Install (userTcp);
  app3.Start (Seconds (10.0 + jitter->GetValue ()));
  app3.Stop (Seconds (290.0));

  Ipv4GlobalRoutingHelper::PopulateRoutingTables ();

  
  FlowMonitorHelper flowmon;
  Ptr<FlowMonitor> monitor = flowmon.InstallAll ();

  Simulator::Stop (Seconds (300.0));

  std::cout << "Starting simulation (AttackRate=" << attackRate << ", Run=" << run << ")..." << std::endl;
  Simulator::Run ();

  tcpFile.close ();
  udpFile.close ();
  attFile.close ();

  auto getHostName = [&](Ipv4Address addr) {
    if (addr == ifAttacker.GetAddress (0)) return std::string ("Attacker (UDP)");
    if (addr == ifUserUdp.GetAddress (0))  return std::string ("UDP-user");
    if (addr == ifUserTcp.GetAddress (0))  return std::string ("TCP-user");
    if (addr == ifServer.GetAddress (1))   return std::string ("Server");
    return std::string ("Router");
  };

  monitor->CheckForLostPackets ();
  Ptr<Ipv4FlowClassifier> classifier = DynamicCast<Ipv4FlowClassifier> (flowmon.GetClassifier ());
  std::map<FlowId, FlowMonitor::FlowStats> stats = monitor->GetFlowStats ();

  std::cout << "\n================ RESULTS (AttackRate=" << attackRate << ", Run=" << run << ") ================\n";
  for (auto it = stats.begin (); it != stats.end (); ++it)
    {
      Ipv4FlowClassifier::FiveTuple t = classifier->FindFlow (it->first);
      std::string srcName = getHostName (t.sourceAddress);
      std::string dstName = getHostName (t.destinationAddress);

      double packetLossRate = (it->second.txPackets > 0) ?
        ((double)it->second.lostPackets / it->second.txPackets) * 100.0 : 0.0;
      double activeDuration = (srcName == "Attacker (UDP)") ? 180.0 : 280.0;
      double throughputKbps = (it->second.rxBytes * 8.0) / (activeDuration * 1000.0);

      std::cout << "Flow (" << srcName << " -> " << dstName << "):\n";
      std::cout << "  - Sent packets:     " << it->second.txPackets << "\n";
      std::cout << "  - Received packets: " << it->second.rxPackets << "\n";
      std::cout << "  - Lost packets:     " << it->second.lostPackets << "\n";
      std::cout << "  - Packet loss:      " << packetLossRate << " %\n";
      std::cout << "  - Avg throughput:   " << throughputKbps << " kbps\n";
      std::cout << "-------------------------------------------------------------\n";
    }

  Simulator::Destroy ();
  return 0;
}
