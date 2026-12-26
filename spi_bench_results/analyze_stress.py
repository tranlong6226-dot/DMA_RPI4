import os
import re
import pandas as pd
import numpy as np
import matplotlib.pyplot as plt

BASE_DIR = os.path.expanduser("~/Downloads/spi_bench_results")
CHART_DIR = os.path.join(BASE_DIR, "charts")
os.makedirs(CHART_DIR, exist_ok=True)

df_idle = pd.read_csv(os.path.join(BASE_DIR, "summary_all.csv"))
with open(os.path.join(BASE_DIR, "summary_stress.log"), "r", encoding="utf-8", errors="ignore") as f:
    log_text = f.read()

# --- 1. Parse KB4-A (SPI under 100% CPU stress) ---
kb4a_rows = []
for blk in log_text.split("=== [KB4A]")[1:]:
    m_hdr = re.search(r"mode=(dma|cpu)\s+speed=(\d+)MHz", blk)
    m_fr  = re.search(r"Frames hop le\s*:\s*(\d+)/(\d+)\s*\(CRC PASS=(\d+),\s*CRC ERR=(\d+),\s*HDR ERR=(\d+)\)", blk)
    m_fps = re.search(r"FPS thuc te\s*:\s*([\d.]+)", blk)
    m_tp  = re.search(r"Băng thông SPI\s*:\s*([\d.]+)\s*MB/s\s*\(Hieu suat\s*([\d.]+)%", blk)
    m_lat = re.search(r"Do tre truyen\s*:\s*Avg=([\d.]+)\s*ms\s*\|\s*P95=([\d.]+)\s*ms\s*\|\s*Max=([\d.]+)", blk)
    if not (m_hdr and m_fr and m_fps and m_tp and m_lat):
        continue
    mode, mhz = m_hdr.group(1).upper(), int(m_hdr.group(2))
    csv_path = os.path.join(BASE_DIR, f"kb4a_stress_{mode.lower()}_{mhz}mhz_c4096.csv")
    jitter_std = pd.read_csv(csv_path)["xfer_ms"].std() if os.path.exists(csv_path) else np.nan

    idle_row = df_idle[(df_idle["kb"] == "kb1") & (df_idle["mode"] == mode) & (df_idle["mhz"] == mhz)].iloc[0]
    idle_csv = os.path.join(BASE_DIR, f"kb1_jpeg_{mode.lower()}_{mhz}mhz_c4096.csv")
    idle_std = pd.read_csv(idle_csv)["xfer_ms"].std() if os.path.exists(idle_csv) else np.nan

    tp_stress = float(m_tp.group(1))
    tp_drop_pct = (tp_stress - idle_row["throughput_MBps"]) / idle_row["throughput_MBps"] * 100.0

    kb4a_rows.append({
        "mhz": mhz, "mode": mode,
        "valid": f"{m_fr.group(1)}/{m_fr.group(2)}", "crc_err": int(m_fr.group(4)),
        "tp_idle": idle_row["throughput_MBps"], "tp_stress": tp_stress, "tp_change_pct": round(tp_drop_pct, 2),
        "lat_avg_idle": idle_row["lat_avg_ms"], "lat_avg_stress": float(m_lat.group(1)),
        "lat_max_idle": idle_row["lat_max_ms"], "lat_max_stress": float(m_lat.group(3)),
        "jitter_std_idle": round(idle_std, 2), "jitter_std_stress": round(jitter_std, 2),
    })

df_4a = pd.DataFrame(kb4a_rows).sort_values(["mhz", "mode"]).reset_index(drop=True)

# --- 2. Parse KB4-B (Compute throughput bogo ops/s) ---
kb4b_rows = []
for blk in log_text.split("=== [KB4B]")[1:]:
    m_tag = re.match(r"\s*([A-Z0-9_]+)", blk)
    m_ops = re.search(r"\bcpu\s+(\d+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)", blk)
    if m_tag and m_ops:
        kb4b_rows.append({
            "scenario": m_tag.group(1),
            "bogo_ops_s": float(m_ops.group(5))
        })

df_4b = pd.DataFrame(kb4b_rows)
base_ops = df_4b[df_4b["scenario"] == "BASELINE"]["bogo_ops_s"].values[0]
df_4b["retained_pct"] = (df_4b["bogo_ops_s"] / base_ops * 100.0).round(2)
df_4b["overhead_pct"] = (100.0 - df_4b["retained_pct"]).round(2)

print("=== KET QUA KB4-A: SPI KHI RANG (KB1) VS KHI CPU 100% (KB4A) ===")
print(df_4a.to_string(index=False))
print("\n=== KET QUA KB4-B: NANG LUC TINH TOAN CON LAI CUA CPU (matrixprod) ===")
print(df_4b.to_string(index=False))

df_4a.to_csv(os.path.join(BASE_DIR, "summary_kb4a_spi_stressed.csv"), index=False)
df_4b.to_csv(os.path.join(BASE_DIR, "summary_kb4b_compute.csv"), index=False)

# --- 3. Ve bieu do 3 khung (300 DPI) ---
plt.rcParams.update({"font.size": 10, "axes.grid": True, "grid.alpha": 0.35})
fig, axes = plt.subplots(1, 3, figsize=(16, 4.8))

# Khung 1: Bang thong SPI (Idle vs Stressed)
labels_a = [f"{r['mhz']}MHz\n{r['mode']}" for _, r in df_4a.iterrows()]
x = np.arange(len(labels_a)); w = 0.35
b1 = axes[0].bar(x - w/2, df_4a["tp_idle"], w, label="CPU Ranh (KB1)", color="#4c78a8")
b2 = axes[0].bar(x + w/2, df_4a["tp_stress"], w, label="CPU 100% (KB4A)", color="#f58518")
axes[0].bar_label(b1, fmt="%.2f", fontsize=8, padding=2)
axes[0].bar_label(b2, fmt="%.2f", fontsize=8, padding=2)
axes[0].set_xticks(x); axes[0].set_xticklabels(labels_a)
axes[0].set_title("KB4-A: Bang thong SPI (Ranh vs CPU 100%)")
axes[0].set_ylabel("Throughput (MB/s)"); axes[0].legend()

# Khung 2: Do tre Max va phan phoi Jitter tai 25 MHz duoi tai 100% CPU
c_dma_idle = pd.read_csv(os.path.join(BASE_DIR, "kb1_jpeg_dma_25mhz_c4096.csv"))["xfer_ms"]
c_dma_str  = pd.read_csv(os.path.join(BASE_DIR, "kb4a_stress_dma_25mhz_c4096.csv"))["xfer_ms"]
c_cpu_idle = pd.read_csv(os.path.join(BASE_DIR, "kb1_jpeg_cpu_25mhz_c4096.csv"))["xfer_ms"]
c_cpu_str  = pd.read_csv(os.path.join(BASE_DIR, "kb4a_stress_cpu_25mhz_c4096.csv"))["xfer_ms"]
axes[1].boxplot([c_dma_idle, c_dma_str, c_cpu_idle, c_cpu_str],
                tick_labels=["DMA\nRanh", "DMA\nStress", "CPU\nRanh", "CPU\nStress"],
                patch_artist=True)
axes[1].set_title("KB4-A: Phan phoi do tre & Jitter (25 MHz)")
axes[1].set_ylabel("Transfer time (ms)")

# Khung 3: Nang luc tinh toan nen giu lai duoc (% so voi Baseline)
order_b = ["BASELINE", "WITH_DMA_20MHZ", "WITH_CPU_20MHZ", "WITH_DMA_25MHZ", "WITH_CPU_25MHZ"]
lbl_b   = ["Baseline\n(No SPI)", "DMA\n20MHz", "CPU\n20MHz", "DMA\n25MHz", "CPU\n25MHz"]
colors_b = ["#7f7f7f", "#1f77b4", "#d62728", "#1f77b4", "#d62728"]
vals_b = [df_4b[df_4b["scenario"] == k]["retained_pct"].values[0] for k in order_b]
bars = axes[2].bar(np.arange(len(lbl_b)), vals_b, color=colors_b, width=0.55)
axes[2].bar_label(bars, fmt="%.1f%%", fontsize=8, padding=2)
axes[2].set_ylim(max(0, min(vals_b) - 10), 106)
axes[2].set_xticks(np.arange(len(lbl_b))); axes[2].set_xticklabels(lbl_b)
axes[2].set_title("KB4-B: Hieu nang tinh toan CPU con lai (%)")
axes[2].set_ylabel("% bogo ops/s so voi Baseline")

fig.tight_layout()
chart_path = os.path.join(CHART_DIR, "kb4_cpu_contention.png")
fig.savefig(chart_path, dpi=300)
plt.close(fig)
print(f"\nDa luu bieu do KB4: {chart_path}")
