import re
import shutil
import subprocess
import pandas as pd

# Define the four simulation scenarios (Label, C++ attackRate argument)
SCENARIOS = [
    ("Scenario 1: Baseline (0 Mbps)", "0Mbps"),
    ("Scenario 2: Moderate DoS (5 Mbps)", "5Mbps"),
    ("Scenario 3: Link-Saturating DoS (10 Mbps)", "10Mbps"),
    ("Scenario 4: Severe DoS (50 Mbps)", "50Mbps"),
]

# Run each scenario 5 times with different RNG run numbers for statistical validity
RUNS = [1, 2, 3, 4, 5]

records = []

for scenario_label, rate in SCENARIOS:
    for run in RUNS:
        cmd = [
            "./ns3",
            "run",
            f"scratch/project-ddos --attackRate={rate} --run={run}",
        ]
        print(f"Running {scenario_label} | Run {run}...")
        result = subprocess.run(cmd, capture_output=True, text=True, check=True)
        stdout = result.stdout

        # Save a copy of the per-packet CSV logs from Scenario 4 (50 Mbps, Run 1) for plotting
        if rate == "50Mbps" and run == 1:
            for prefix in ["tcp", "udp", "attacker"]:
                shutil.copyfile(
                    f"{prefix}_throughput.csv",
                    f"{prefix}_throughput_50Mbps_run1.csv",
                )

        # Parse the FlowMonitor output blocks printed by project-ddos.cc
        blocks = stdout.split("Flow (")
        flow_data = {}
        for block in blocks[1:]:
            header, body = block.split("):\n", 1)
            sent = int(re.search(r"Sent packets:\s+(\d+)", body).group(1))
            recv = int(re.search(r"Received packets:\s+(\d+)", body).group(1))
            lost = int(re.search(r"Lost packets:\s+(\d+)", body).group(1))
            loss_pct = float(re.search(r"Packet loss:\s+([\d.]+)", body).group(1))
            tput_kbps = float(re.search(r"Avg throughput:\s+([\d.]+)", body).group(1))

            flow_data[header] = {
                "sent": sent,
                "recv": recv,
                "lost": lost,
                "loss_pct": loss_pct,
                "tput_kbps": tput_kbps,
            }

        # Store metrics for each monitored traffic flow
        for flow_name in ["TCP-user -> Server", "UDP-user -> Server", "Attacker (UDP) -> Server"]:
            metrics = flow_data.get(
                flow_name,
                {"sent": 0, "recv": 0, "lost": 0, "loss_pct": 0.0, "tput_kbps": 0.0},
            )
            records.append({
                "Scenario": scenario_label,
                "AttackRate": rate,
                "Run": run,
                "Flow": flow_name,
                "SentPackets": metrics["sent"],
                "ReceivedPackets": metrics["recv"],
                "LostPackets": metrics["lost"],
                "PacketLossPct": metrics["loss_pct"],
                "ThroughputKbps": metrics["tput_kbps"],
            })

# Export raw metrics for all 20 runs
df = pd.DataFrame(records)
df.to_csv("all_simulation_runs.csv", index=False)

# Compute Mean and Standard Deviation (SD) across the 5 runs per scenario
summary_rows = []
print("\n================ IEEE SUMMARY TABLE (MEAN ± SD OVER 5 RUNS) ================")
for (scenario_label, flow_name), group in df.groupby(["Scenario", "Flow"], sort=False):
    # Skip attacker row in the Baseline scenario where no attack traffic is generated
    if scenario_label.startswith("Scenario 1") and "Attacker" in flow_name:
        continue

    sent_mean, sent_std = group["SentPackets"].mean(), group["SentPackets"].std()
    recv_mean, recv_std = group["ReceivedPackets"].mean(), group["ReceivedPackets"].std()
    loss_mean, loss_std = group["PacketLossPct"].mean(), group["PacketLossPct"].std()
    tput_mean, tput_std = group["ThroughputKbps"].mean(), group["ThroughputKbps"].std()

    summary_rows.append({
        "Scenario": scenario_label,
        "Flow": flow_name,
        "Sent (Mean ± SD)": f"{sent_mean:.1f} ± {sent_std:.1f}",
        "Received (Mean ± SD)": f"{recv_mean:.1f} ± {recv_std:.1f}",
        "Packet Loss % (Mean ± SD)": f"{loss_mean:.2f} ± {loss_std:.2f}",
        "Throughput kbps (Mean ± SD)": f"{tput_mean:.1f} ± {tput_std:.1f}",
    })

    print(
        f"{scenario_label:42s} | {flow_name:24s} | "
        f"Loss: {loss_mean:6.2f} ± {loss_std:4.2f} % | "
        f"Tput: {tput_mean:6.1f} ± {tput_std:4.1f} kbps"
    )

summary_df = pd.DataFrame(summary_rows)
summary_df.to_csv("ieee_summary_table.csv", index=False)
print("\nSaved raw results to 'all_simulation_runs.csv' and summary table to 'ieee_summary_table.csv'.")
