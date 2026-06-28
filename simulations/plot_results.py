"""
plot_results.py  -  Campus Network Simulation Results Plotter
Run from simulations/ directory:  python plot_results.py
Requirements: pip install matplotlib numpy
"""

import os, re
import numpy as np
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt

RESULTS_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "results")
OUT_DIR     = os.path.join(os.path.dirname(os.path.abspath(__file__)), "plots")
os.makedirs(OUT_DIR, exist_ok=True)

CONFIGS        = ["Static", "StaticBursty", "RIP", "RIPBursty", "OSPF", "OSPFBursty"]
CBR_CONFIGS    = ["Static", "RIP", "OSPF"]
BURSTY_CONFIGS = ["StaticBursty", "RIPBursty", "OSPFBursty"]
PROTOCOLS      = ["Static", "RIP", "OSPF"]
ROUTERS        = ["coreRouter", "seRouter", "eeRouter", "bbaRouter", "adminRouter"]

COLORS = {
    "Static":       "#e74c3c",
    "StaticBursty": "#c0392b",
    "RIP":          "#3498db",
    "RIPBursty":    "#2980b9",
    "OSPF":         "#2ecc71",
    "OSPFBursty":   "#27ae60",
}
LSTYLES = {"Static": "-", "RIP": "--", "OSPF": ":"}

# ─────────────────────────────────────────────────────────────────────────────
# PARSERS
# ─────────────────────────────────────────────────────────────────────────────
def parse_sca(config):
    path = os.path.join(RESULTS_DIR, f"{config}-0.sca")
    data = {}
    if not os.path.exists(path):
        print(f"  [WARN] {path} not found"); return data
    with open(path, "r", errors="replace") as f:
        content = f.read()
    for m in re.finditer(r'^scalar\s+(\S+)\s+(\S+)\s+([\-\d.eE+]+)', content, re.MULTILINE):
        try: data[(m.group(1), m.group(2))] = float(m.group(3))
        except ValueError: pass
    return data

def parse_vec(config):
    path = os.path.join(RESULTS_DIR, f"{config}-0.vec")
    vectors, lookup = {}, {}
    if not os.path.exists(path):
        print(f"  [WARN] {path} not found"); return vectors, lookup
    with open(path, "r", errors="replace") as f:
        lines = f.readlines()
    for line in lines:
        line = line.strip()
        m = re.match(r'^vector\s+(\d+)\s+(\S+)\s+(\S+)', line)
        if m:
            vid = int(m.group(1))
            vectors[vid] = (m.group(2), m.group(3), [], [])
            lookup[(m.group(2), m.group(3))] = vid
            continue
        m = re.match(r'^(\d+)\s+\d+\s+([\d.eE+\-]+)\s+([\d.eE+\-]+)', line)
        if m:
            vid = int(m.group(1))
            if vid in vectors:
                vectors[vid][2].append(float(m.group(2)))
                vectors[vid][3].append(float(m.group(3)))
    return vectors, lookup

def get_scalar(sca, module_pat, name):
    for (mod, nm), val in sca.items():
        if module_pat in mod and nm == name: return val
    return None

def get_vector(vectors, lookup, module_pat, name):
    for (mod, nm), vid in lookup.items():
        if module_pat in mod and nm == name:
            _, _, t, v = vectors[vid]
            return np.array(t), np.array(v)
    return None, None

def get_all_vectors(vectors, lookup, module_pat, name):
    result = []
    for (mod, nm), vid in lookup.items():
        if module_pat in mod and nm == name:
            _, _, t, v = vectors[vid]
            result.append((mod, np.array(t), np.array(v)))
    return result

# ─────────────────────────────────────────────────────────────────────────────
# LOAD DATA
# ─────────────────────────────────────────────────────────────────────────────
print("Loading result files...")
sca, vecs, vlkp = {}, {}, {}
for cfg in CONFIGS:
    sca[cfg] = parse_sca(cfg)
    vecs[cfg], vlkp[cfg] = parse_vec(cfg)
    print(f"  {cfg}: {len(sca[cfg])} scalars, {len(vecs[cfg])} vectors")

# ─────────────────────────────────────────────────────────────────────────────
# METRIC HELPERS
# ─────────────────────────────────────────────────────────────────────────────
def delay_stats(times, values):
    if times is None or len(values) == 0: return None, None, None
    v = np.array(values) * 1000.0
    return float(np.mean(v)), float(np.max(v)), float(np.percentile(v, 95))

def throughput_kbps(times, values, t_start, t_end):
    if times is None or len(times) == 0: return None
    mask = (times >= t_start) & (times <= t_end)
    total_bytes = float(np.sum(values[mask])) if values[mask].size > 0 else 0
    return (total_bytes * 8) / ((t_end - t_start) * 1000.0)

def rip_convergence_time(config):
    last_change = 0.0
    for r in ROUTERS:
        for _, t, v in get_all_vectors(vecs[config], vlkp[config], r+".rip", "numRoutes:vector"):
            if len(t) == 0: continue
            mask = t < 55.0
            t_pre, v_pre = t[mask], v[mask]
            if len(v_pre) < 2: continue
            changes = np.where(np.diff(v_pre) != 0)[0]
            if len(changes) > 0:
                last_change = max(last_change, float(t_pre[changes[-1]+1]))
    return last_change if last_change > 0 else None

def ospf_convergence_time(config):
    # Use first packet received minus traffic start time
    times, _ = get_vector(vecs[config], vlkp[config], "appServer", "packetReceived:vector")
    if times is None or len(times) == 0: return None
    return float(times[0])   # absolute time; traffic starts at 25s so ~25s = instant

def packets_lost(config):
    expected = abs(get_scalar(sca[config], "appServer", "packetDeliveryRatio_pct") or 0)
    rcvd = get_scalar(sca[config], "appServer", "totalPacketsReceived") or 0
    # lost = expected_total - received
    # expected_total from expectedPackets parameter
    if "Static" in config:
        exp_total = 16200 if "Bursty" in config else 1620
    else:
        exp_total = 14400 if "Bursty" in config else 1440
    return int(exp_total - rcvd)

# ─────────────────────────────────────────────────────────────────────────────
# COMPUTE ALL METRICS
# ─────────────────────────────────────────────────────────────────────────────
print("\nComputing metrics...")
metrics = {}
for cfg in CONFIGS:
    m = {}
    m["pdr"]   = abs(get_scalar(sca[cfg], "appServer", "packetDeliveryRatio_pct") or 0)
    m["rcvd"]  = int(get_scalar(sca[cfg], "appServer", "totalPacketsReceived") or 0)
    m["lost"]  = packets_lost(cfg)

    t_delay, v_delay = get_vector(vecs[cfg], vlkp[cfg], "appServer", "endToEndDelay:vector")
    m["delay_mean"], m["delay_max"], m["delay_p95"] = delay_stats(t_delay, v_delay)

    t_rcvd, v_rcvd = get_vector(vecs[cfg], vlkp[cfg], "appServer", "packetReceived:vector")
    t_start = 20.0 if "Static" in cfg else 25.0
    m["throughput_kbps"] = throughput_kbps(t_rcvd, v_rcvd, t_start, 55.0)

    # Routing overhead
    if "RIP" in cfg:
        m["overhead"] = int(sum(
            get_scalar(sca[cfg], r+".rip", "sentUpdate:count") or 0 for r in ROUTERS))
        m["overhead_label"] = "RIP updates"
    elif "OSPF" in cfg:
        elog = os.path.join(RESULTS_DIR, f"{cfg}-#0.elog")
        cnt = 0
        if os.path.exists(elog):
            with open(elog, "r", errors="replace") as f:
                for line in f:
                    if "LSA" in line: cnt += 1
        m["overhead"] = cnt
        m["overhead_label"] = "LSA lines"
    else:
        m["overhead"] = 0
        m["overhead_label"] = "none"

    # Convergence
    if "Static" in cfg:
        m["convergence_s"] = 0.0
    elif "RIP" in cfg:
        m["convergence_s"] = rip_convergence_time(cfg)
    else:
        m["convergence_s"] = ospf_convergence_time(cfg)

    # Recovery: theoretical based on timers
    if "Static" in cfg:
        m["recovery_s"] = None   # never
    elif "RIP" in cfg:
        m["recovery_s"] = 30.0  # routeExpiryTime = 30s
    else:
        m["recovery_s"] = 8.0   # deadInterval = 8s

    metrics[cfg] = m
    print(f"  {cfg}: PDR={m['pdr']:.2f}%  lost={m['lost']}  "
          f"delay={m['delay_mean']:.3f}ms  tput={m['throughput_kbps']:.1f}kbps  "
          f"overhead={m['overhead']}")

# ═══════════════════════════════════════════════════════════════════════════════
# FIG 1 — PDR Bar Chart
# ═══════════════════════════════════════════════════════════════════════════════
fig, ax = plt.subplots(figsize=(11, 5))
pdrs   = [metrics[c]["pdr"]   for c in CONFIGS]
colors = [COLORS[c]           for c in CONFIGS]
bars = ax.bar(CONFIGS, pdrs, color=colors, edgecolor='black', linewidth=0.7)
ax.bar_label(bars, fmt='%.2f%%', padding=3, fontsize=9)
ax.set_ylim(0, 108)
ax.set_ylabel("Packet Delivery Ratio (%)")
ax.set_title("Packet Delivery Ratio — All Configurations")
ax.axhline(100, color='gray', linestyle='--', linewidth=0.8, label='100% reference')
ax.legend()
plt.xticks(rotation=10)
plt.tight_layout()
plt.savefig(os.path.join(OUT_DIR, "fig1_pdr.png"), dpi=150)
plt.close()
print("Saved fig1_pdr.png")

# ═══════════════════════════════════════════════════════════════════════════════
# FIG 2 — E2E Delay: Mean / P95 / Max grouped bar (CBR)
# ═══════════════════════════════════════════════════════════════════════════════
fig, ax = plt.subplots(figsize=(10, 5))
x = np.arange(len(CBR_CONFIGS))
w = 0.25
means = [metrics[c]["delay_mean"] or 0 for c in CBR_CONFIGS]
maxes = [metrics[c]["delay_max"]  or 0 for c in CBR_CONFIGS]
p95s  = [metrics[c]["delay_p95"]  or 0 for c in CBR_CONFIGS]
b1 = ax.bar(x-w,  means, w, label='Mean',        color='#3498db', edgecolor='black', linewidth=0.7)
b2 = ax.bar(x,    p95s,  w, label='95th pctile', color='#e67e22', edgecolor='black', linewidth=0.7)
b3 = ax.bar(x+w,  maxes, w, label='Max',         color='#e74c3c', edgecolor='black', linewidth=0.7)
for b in [b1, b2, b3]: ax.bar_label(b, fmt='%.2f', padding=2, fontsize=8)
ax.set_xticks(x); ax.set_xticklabels(CBR_CONFIGS)
ax.set_ylabel("End-to-End Delay (ms)")
ax.set_title("End-to-End Delay Statistics — CBR")
ax.legend()
plt.tight_layout()
plt.savefig(os.path.join(OUT_DIR, "fig2_e2e_delay_stats.png"), dpi=150)
plt.close()
print("Saved fig2_e2e_delay_stats.png")

# ═══════════════════════════════════════════════════════════════════════════════
# FIG 3 — Packets received rate per second (sliding window) — shows failure gap
# ═══════════════════════════════════════════════════════════════════════════════
fig, axes = plt.subplots(1, 2, figsize=(16, 5))

def packets_per_second(times, window=2.0, t_max=150):
    """Compute packets/second in sliding windows."""
    bins = np.arange(0, t_max + window, window)
    counts, _ = np.histogram(times, bins=bins)
    bin_centers = (bins[:-1] + bins[1:]) / 2
    return bin_centers, counts / window

for ax_idx, (ax, title, t_range) in enumerate(zip(
        axes,
        ["Full Simulation (t=0-150s)", "Failure Window (t=55-130s)"],
        [(0, 150), (55, 130)])):
    for cfg in CBR_CONFIGS:
        t, v = get_vector(vecs[cfg], vlkp[cfg], "appServer", "packetReceived:vector")
        if t is not None and len(t) > 0:
            bin_t, rate = packets_per_second(t)
            mask = (bin_t >= t_range[0]) & (bin_t <= t_range[1])
            ax.plot(bin_t[mask], rate[mask], label=cfg,
                    color=COLORS[cfg], linewidth=2.0,
                    linestyle=LSTYLES.get(cfg, '-'))
    ax.axvline(60,  color='red',   linestyle='--', linewidth=1.5, label='Failure t=60s')
    ax.axvline(120, color='green', linestyle='--', linewidth=1.5, label='Restore t=120s')
    ax.set_xlabel("Simulation Time (s)")
    ax.set_ylabel("Packets/second at AppServer")
    ax.set_title(title)
    ax.legend(fontsize=8)
    ax.grid(True, alpha=0.3)

fig.suptitle("Packet Arrival Rate at AppServer — CBR\n"
             "(Drop in rate at t=60s shows SE hosts affected; rate recovers at t=120s)", fontsize=11)
plt.tight_layout()
plt.savefig(os.path.join(OUT_DIR, "fig3_packet_rate_cbr.png"), dpi=150)
plt.close()
print("Saved fig3_packet_rate_cbr.png")

# ═══════════════════════════════════════════════════════════════════════════════
# FIG 4 — E2E Delay smoothed over time (rolling mean, CBR)
# ═══════════════════════════════════════════════════════════════════════════════
fig, ax = plt.subplots(figsize=(12, 5))
for cfg in CBR_CONFIGS:
    t, v = get_vector(vecs[cfg], vlkp[cfg], "appServer", "endToEndDelay:vector")
    if t is not None and len(t) > 0:
        v_ms = np.array(v) * 1000.0
        # Rolling mean over 20 samples to smooth oscillation
        window = 20
        if len(v_ms) >= window:
            v_smooth = np.convolve(v_ms, np.ones(window)/window, mode='valid')
            t_smooth = t[window-1:]
        else:
            v_smooth, t_smooth = v_ms, t
        ax.plot(t_smooth, v_smooth, label=cfg,
                color=COLORS[cfg], linewidth=2.0,
                linestyle=LSTYLES.get(cfg, '-'))
ax.axvline(60,  color='red',   linestyle='--', linewidth=1.5, label='Failure t=60s')
ax.axvline(120, color='green', linestyle='--', linewidth=1.5, label='Restore t=120s')
ax.set_xlabel("Simulation Time (s)")
ax.set_ylabel("End-to-End Delay (ms) — 20-sample rolling mean")
ax.set_title("End-to-End Delay Over Time — CBR (Smoothed)")
ax.legend()
ax.grid(True, alpha=0.3)
plt.tight_layout()
plt.savefig(os.path.join(OUT_DIR, "fig4_e2e_delay_time.png"), dpi=150)
plt.close()
print("Saved fig4_e2e_delay_time.png")

# ═══════════════════════════════════════════════════════════════════════════════
# FIG 5 — Throughput steady-state
# ═══════════════════════════════════════════════════════════════════════════════
fig, ax = plt.subplots(figsize=(11, 5))
tputs  = [metrics[c]["throughput_kbps"] or 0 for c in CONFIGS]
colors = [COLORS[c] for c in CONFIGS]
bars = ax.bar(CONFIGS, tputs, color=colors, edgecolor='black', linewidth=0.7)
ax.bar_label(bars, fmt='%.1f kbps', padding=3, fontsize=9)
ax.set_ylabel("Throughput (kbps)")
ax.set_title("Throughput at AppServer — Steady-State Window (t=20-55s)")
plt.xticks(rotation=10)
plt.tight_layout()
plt.savefig(os.path.join(OUT_DIR, "fig5_throughput.png"), dpi=150)
plt.close()
print("Saved fig5_throughput.png")

# ═══════════════════════════════════════════════════════════════════════════════
# FIG 6 — RIP Routing Overhead per Router
# ═══════════════════════════════════════════════════════════════════════════════
fig, ax = plt.subplots(figsize=(10, 5))
x = np.arange(len(ROUTERS))
w = 0.35
rip_counts  = [get_scalar(sca["RIP"],       r+".rip", "sentUpdate:count") or 0 for r in ROUTERS]
ripb_counts = [get_scalar(sca["RIPBursty"], r+".rip", "sentUpdate:count") or 0 for r in ROUTERS]
b1 = ax.bar(x-w/2, rip_counts,  w, label='RIP CBR',    color=COLORS["RIP"],       edgecolor='black', linewidth=0.7)
b2 = ax.bar(x+w/2, ripb_counts, w, label='RIP Bursty', color=COLORS["RIPBursty"], edgecolor='black', linewidth=0.7)
ax.bar_label(b1, fmt='%d', padding=2, fontsize=8)
ax.bar_label(b2, fmt='%d', padding=2, fontsize=8)
ax.set_xticks(x); ax.set_xticklabels(ROUTERS, rotation=15)
ax.set_ylabel("RIP Updates Sent")
ax.set_title("RIP Routing Overhead — Updates Sent per Router")
ax.legend()
plt.tight_layout()
plt.savefig(os.path.join(OUT_DIR, "fig6_rip_overhead.png"), dpi=150)
plt.close()
print("Saved fig6_rip_overhead.png")

# ═══════════════════════════════════════════════════════════════════════════════
# FIG 7 — RIP Convergence: numRoutes over time
# ═══════════════════════════════════════════════════════════════════════════════
fig, ax = plt.subplots(figsize=(12, 5))
rcols = ['#e74c3c','#3498db','#2ecc71','#f39c12','#9b59b6']
for i, r in enumerate(ROUTERS):
    for _, t, v in get_all_vectors(vecs["RIP"], vlkp["RIP"], r+".rip", "numRoutes:vector"):
        if len(t) > 0:
            ax.step(t, v, label=r, color=rcols[i], linewidth=1.5, where='post')
ax.axvline(60,  color='red',   linestyle='--', linewidth=1.5, label='Failure t=60s')
ax.axvline(120, color='green', linestyle='--', linewidth=1.5, label='Restore t=120s')
ax.set_xlabel("Simulation Time (s)")
ax.set_ylabel("Routes in Table")
ax.set_title("RIP Convergence — Route Table Size Over Time")
ax.legend(fontsize=8)
ax.grid(True, alpha=0.3)
plt.tight_layout()
plt.savefig(os.path.join(OUT_DIR, "fig7_rip_convergence.png"), dpi=150)
plt.close()
print("Saved fig7_rip_convergence.png")

# ═══════════════════════════════════════════════════════════════════════════════
# FIG 8 — CBR vs Bursty PDR
# ═══════════════════════════════════════════════════════════════════════════════
fig, ax = plt.subplots(figsize=(9, 5))
x = np.arange(len(PROTOCOLS))
w = 0.35
cbr_pdrs    = [metrics[p]["pdr"]          for p in PROTOCOLS]
bursty_pdrs = [metrics[p+"Bursty"]["pdr"] for p in PROTOCOLS]
b1 = ax.bar(x-w/2, cbr_pdrs,    w, label='CBR',   color=[COLORS[p]          for p in PROTOCOLS], edgecolor='black', linewidth=0.7)
b2 = ax.bar(x+w/2, bursty_pdrs, w, label='Bursty', color=[COLORS[p+"Bursty"] for p in PROTOCOLS], edgecolor='black', linewidth=0.7)
ax.bar_label(b1, fmt='%.2f%%', padding=3, fontsize=9)
ax.bar_label(b2, fmt='%.2f%%', padding=3, fontsize=9)
ax.set_xticks(x); ax.set_xticklabels(PROTOCOLS)
ax.set_ylim(0, 108)
ax.set_ylabel("PDR (%)")
ax.set_title("PDR: CBR vs Bursty — All Protocols")
ax.legend()
plt.tight_layout()
plt.savefig(os.path.join(OUT_DIR, "fig8_pdr_cbr_vs_bursty.png"), dpi=150)
plt.close()
print("Saved fig8_pdr_cbr_vs_bursty.png")

# ═══════════════════════════════════════════════════════════════════════════════
# FIG 9 — Static failure window drops
# ═══════════════════════════════════════════════════════════════════════════════
fig, ax = plt.subplots(figsize=(7, 4))
drop_cfgs = ["Static", "StaticBursty"]
drops = [get_scalar(sca[c], "seRouter", "failureWindowDrops") or 0 for c in drop_cfgs]
bars = ax.bar(drop_cfgs, drops, color=[COLORS[c] for c in drop_cfgs], edgecolor='black', linewidth=0.7)
ax.bar_label(bars, fmt='%d pkts', padding=3, fontsize=10)
ax.set_ylabel("Packets Dropped")
ax.set_title("Static Routing — Drops During SE Link Failure (t=60-120s)")
plt.tight_layout()
plt.savefig(os.path.join(OUT_DIR, "fig9_static_drops.png"), dpi=150)
plt.close()
print("Saved fig9_static_drops.png")

# ═══════════════════════════════════════════════════════════════════════════════
# FIG 10 — Packets Lost comparison
# ═══════════════════════════════════════════════════════════════════════════════
fig, ax = plt.subplots(figsize=(11, 5))
lost   = [metrics[c]["lost"]  for c in CONFIGS]
colors = [COLORS[c]           for c in CONFIGS]
bars = ax.bar(CONFIGS, lost, color=colors, edgecolor='black', linewidth=0.7)
ax.bar_label(bars, fmt='%d', padding=3, fontsize=9)
ax.set_ylabel("Packets Lost")
ax.set_title("Total Packets Lost — All Configurations")
plt.xticks(rotation=10)
plt.tight_layout()
plt.savefig(os.path.join(OUT_DIR, "fig10_packets_lost.png"), dpi=150)
plt.close()
print("Saved fig10_packets_lost.png")

# ═══════════════════════════════════════════════════════════════════════════════
# FIG 11 — Failure recovery comparison bar (theoretical)
# ═══════════════════════════════════════════════════════════════════════════════
fig, ax = plt.subplots(figsize=(7, 4))
rec_protocols = ["Static", "RIP", "OSPF"]
rec_values    = [None, 30.0, 8.0]
rec_labels    = ["Never", "~30s\n(routeExpiryTime)", "~8s\n(deadInterval)"]
rec_colors    = [COLORS["Static"], COLORS["RIP"], COLORS["OSPF"]]
bars = ax.bar(rec_protocols, [0, 30, 8], color=rec_colors, edgecolor='black', linewidth=0.7)
for bar, label in zip(bars, rec_labels):
    ax.text(bar.get_x() + bar.get_width()/2, bar.get_height() + 0.5,
            label, ha='center', va='bottom', fontsize=10, fontweight='bold')
ax.set_ylabel("Failure Recovery Time (seconds)")
ax.set_title("Failure Recovery Time — Theoretical (based on timer config)")
ax.set_ylim(0, 38)
plt.tight_layout()
plt.savefig(os.path.join(OUT_DIR, "fig11_recovery_time.png"), dpi=150)
plt.close()
print("Saved fig11_recovery_time.png")

# ═══════════════════════════════════════════════════════════════════════════════
# SUMMARY TABLE
# ═══════════════════════════════════════════════════════════════════════════════
print("\n" + "="*100)
print(f"{'Config':<14} {'PDR%':>7} {'Lost':>6} {'Mean(ms)':>9} {'P95(ms)':>8} "
      f"{'Max(ms)':>8} {'Tput(kbps)':>11} {'Conv(s)':>8} {'Recov(s)':>9} {'Overhead':>9}")
print("-"*100)
for cfg in CONFIGS:
    m = metrics[cfg]
    def f(v, fmt): return fmt % v if v is not None else "N/A"
    print(f"{cfg:<14} "
          f"{f(m['pdr'],           '%7.2f')} "
          f"{m['lost']:>6} "
          f"{f(m['delay_mean'],    '%9.3f')} "
          f"{f(m['delay_p95'],     '%8.3f')} "
          f"{f(m['delay_max'],     '%8.3f')} "
          f"{f(m['throughput_kbps'],'%11.1f')} "
          f"{f(m['convergence_s'], '%8.2f')} "
          f"{f(m['recovery_s'],    '%9.1f')} "
          f"{m['overhead']:>9}")
print("="*100)
print(f"\nAll plots saved to: {OUT_DIR}")
print("Done.")
