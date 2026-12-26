import os
import re
import glob
import pandas as pd
import numpy as np
import matplotlib.pyplot as plt

BASE_DIR = os.path.expanduser("~/Downloads/spi_bench_results")
CHART_DIR = os.path.join(BASE_DIR, "charts")
os.makedirs(CHART_DIR, exist_ok=True)

def parse_logs():
    records = {}
    for log_name in ["summary_jpeg.log", "summary_rgb565.log"]:
        path = os.path.join(BASE_DIR, log_name)
        if not os.path.exists(path):
            continue
        with open(path, "r", encoding="utf-8", errors="ignore") as f:
            text = f.read()

        blocks = text.split("=== SPI BENCHMARK:")
        for blk in blocks[1:]:
            m_csv = re.search(r"Da luu CSV\s*:\s*(\S+)", blk)
            if not m_csv:
                continue
            fname = os.path.basename(m_csv.group(1))
            m_name = re.match(r"(kb\d+)_(jpeg|rgb565)_(dma|cpu)_(\d+)mhz_c(\d+)\.csv", fname)
            if not m_name:
                continue

            kb, fmt, mode, mhz, chunk = (
                m_name.group(1), m_name.group(2), m_name.group(3),
                int(m_name.group(4)), int(m_name.group(5))
            )
            m_fr  = re.search(r"Frames hop le\s*:\s*(\d+)/(\d+)\s*\(CRC PASS=(\d+),\s*CRC ERR=(\d+),\s*HDR ERR=(\d+)\)", blk)
            m_fps = re.search(r"FPS thuc te\s*:\s*([\d.]+)", blk)
            m_tp  = re.search(r"Băng thông SPI\s*:\s*([\d.]+)\s*MB/s\s*\(Hieu suat\s*([\d.]+)%", blk)
            m_lat = re.search(r"Do tre truyen\s*:\s*Avg=([\d.]+)\s*ms\s*\|\s*P95=([\d.]+)\s*ms\s*\|\s*Max=([\d.]+)", blk)
            m_cpu = re.search(r"Tai CPU Pi 4\s*:\s*Total=([\d.]+)%\s*\|\s*Kernel\(sys\+irq\)=([\d.]+)%", blk)
            m_irq = re.search(r"So ngat \(delta\)\s*:\s*SPI_IRQ=(\d+)\s*\|\s*DMA_IRQ=(\d+)", blk)

            if not (m_fr and m_fps and m_tp and m_lat and m_cpu and m_irq):
                continue

            # Ghi đè nếu có lượt chạy bù phía sau trong log
            records[fname] = {
                "file": fname, "kb": kb, "format": fmt, "mode": mode.upper(),
                "mhz": mhz, "chunk": chunk,
                "valid": int(m_fr.group(1)), "total": int(m_fr.group(2)),
                "crc_err": int(m_fr.group(4)), "hdr_err": int(m_fr.group(5)),
                "fps": float(m_fps.group(1)),
                "throughput_MBps": float(m_tp.group(1)),
                "efficiency_pct": float(m_tp.group(2)),
                "lat_avg_ms": float(m_lat.group(1)),
                "lat_p95_ms": float(m_lat.group(2)),
                "lat_max_ms": float(m_lat.group(3)),
                "cpu_total_pct": float(m_cpu.group(1)),
                "cpu_kernel_pct": float(m_cpu.group(2)),
                "spi_irq": int(m_irq.group(1)),
                "dma_irq": int(m_irq.group(2)),
                "total_irq": int(m_irq.group(1)) + int(m_irq.group(2)),
            }
    df = pd.DataFrame(records.values())
    df = df.sort_values(by=["kb", "mhz", "chunk", "mode"]).reset_index(drop=True)
    return df

df = parse_logs()
summary_csv = os.path.join(BASE_DIR, "summary_all.csv")
df.to_csv(summary_csv, index=False)

pd.set_option("display.max_columns", None)
pd.set_option("display.width", 180)
print("=== BANG TONG HOP TOAN BO 28 CAU HINH ===")
print(df[["kb", "format", "mode", "mhz", "chunk", "valid", "crc_err",
          "throughput_MBps", "efficiency_pct", "fps", "lat_avg_ms",
          "cpu_kernel_pct", "spi_irq", "dma_irq"]].to_string(index=False))

plt.rcParams.update({"font.size": 10, "axes.grid": True, "grid.alpha": 0.35})

# --- BIEU DO 1: KB1 - Quet tan so SPI (5 -> 25 MHz) ---
kb1 = df[df["kb"] == "kb1"]
fig, axes = plt.subplots(1, 3, figsize=(15, 4.5))
for mode, color, marker in [("DMA", "#1f77b4", "o"), ("CPU", "#d62728", "s")]:
    sub = kb1[kb1["mode"] == mode].sort_values("mhz")
    axes[0].plot(sub["mhz"], sub["throughput_MBps"], marker=marker, color=color, linewidth=2, label=mode)
    axes[1].plot(sub["mhz"], sub["lat_avg_ms"], marker=marker, color=color, linewidth=2, label=f"{mode} Avg")
    axes[1].plot(sub["mhz"], sub["lat_p95_ms"], marker=marker, color=color, linestyle="--", alpha=0.6, label=f"{mode} P95")
    axes[2].plot(sub["mhz"], sub["cpu_kernel_pct"], marker=marker, color=color, linewidth=2, label=mode)

# Duong tran ly thuyet SPI
speeds = sorted(kb1["mhz"].unique())
axes[0].plot(speeds, [s / 8.0 * (1e6 / (1024**2)) for s in speeds], "k:", label="Tran ly thuyet")
axes[0].set_title("KB1: Bang thong SPI (JPEG, chunk=4KB)")
axes[0].set_xlabel("Tan so SPI (MHz)"); axes[0].set_ylabel("Throughput (MB/s)"); axes[0].legend()

axes[1].set_title("KB1: Do tre truyen moi frame")
axes[1].set_xlabel("Tan so SPI (MHz)"); axes[1].set_ylabel("Latency (ms)"); axes[1].legend()

axes[2].set_title("KB1: Tai Kernel CPU (sys + irq)")
axes[2].set_xlabel("Tan so SPI (MHz)"); axes[2].set_ylabel("Kernel CPU (%)"); axes[2].legend()

fig.tight_layout()
fig.savefig(os.path.join(CHART_DIR, "kb1_speed_scaling.png"), dpi=300)
plt.close(fig)

# --- BIEU DO 2: KB2 - Quet kich thuoc Chunk (512 B -> 64 KB) ---
kb2 = df[df["kb"] == "kb2"]
chunks = sorted(kb2["chunk"].unique())
chunk_labels = [f"{c//1024}KB" if c >= 1024 else f"{c}B" for c in chunks]
x = np.arange(len(chunks))

fig, axes = plt.subplots(1, 3, figsize=(15, 4.5))
for mode, color, marker in [("DMA", "#1f77b4", "o"), ("CPU", "#d62728", "s")]:
    sub = kb2[kb2["mode"] == mode].sort_values("chunk")
    axes[0].plot(x, sub["throughput_MBps"], marker=marker, color=color, linewidth=2, label=mode)
    axes[1].plot(x, sub["cpu_kernel_pct"], marker=marker, color=color, linewidth=2, label=mode)
    axes[2].plot(x, sub["total_irq"], marker=marker, color=color, linewidth=2, label=mode)

for ax in axes:
    ax.set_xticks(x); ax.set_xticklabels(chunk_labels); ax.set_xlabel("Kich thuoc Chunk")

axes[0].set_title("KB2: Bang thong theo Chunk (15 MHz)")
axes[0].set_ylabel("Throughput (MB/s)"); axes[0].legend()

axes[1].set_title("KB2: Tai Kernel CPU theo Chunk")
axes[1].set_ylabel("Kernel CPU (%)"); axes[1].legend()

axes[2].set_yscale("log")
axes[2].set_title("KB2: Tong so ngat (SPI + DMA, thang Log)")
axes[2].set_ylabel("So ngat (100 frames)"); axes[2].legend()

fig.tight_layout()
fig.savefig(os.path.join(CHART_DIR, "kb2_chunk_scaling.png"), dpi=300)
plt.close(fig)

# --- BIEU DO 3: KB3 - Anh tho RGB565 (1.28 MB) ---
kb3 = df[df["kb"] == "kb3"].copy()
kb3["cfg"] = kb3.apply(lambda r: f"{r['mhz']}MHz\n{r['chunk']//1024}KB", axis=1)
cfgs = ["10MHz\n4KB", "10MHz\n64KB", "20MHz\n4KB", "20MHz\n64KB"]
x = np.arange(len(cfgs))
w = 0.35

fig, axes = plt.subplots(1, 3, figsize=(15, 4.5))
for idx, (col, title, ylabel) in enumerate([
    ("throughput_MBps", "KB3 (RGB565): Bang thong SPI", "Throughput (MB/s)"),
    ("lat_avg_ms", "KB3 (RGB565): Do tre trung binh", "Latency (ms)"),
    ("cpu_kernel_pct", "KB3 (RGB565): Tai Kernel CPU", "Kernel CPU (%)"),
]):
    dma_vals = [kb3[(kb3["cfg"] == c) & (kb3["mode"] == "DMA")][col].values[0] for c in cfgs]
    cpu_vals = [kb3[(kb3["cfg"] == c) & (kb3["mode"] == "CPU")][col].values[0] for c in cfgs]
    b1 = axes[idx].bar(x - w/2, dma_vals, w, label="DMA", color="#1f77b4")
    b2 = axes[idx].bar(x + w/2, cpu_vals, w, label="CPU", color="#d62728")
    axes[idx].bar_label(b1, fmt="%.2f", fontsize=8, padding=2)
    axes[idx].bar_label(b2, fmt="%.2f", fontsize=8, padding=2)
    axes[idx].set_xticks(x); axes[idx].set_xticklabels(cfgs)
    axes[idx].set_title(title); axes[idx].set_ylabel(ylabel); axes[idx].legend()

fig.tight_layout()
fig.savefig(os.path.join(CHART_DIR, "kb3_rgb565_comparison.png"), dpi=300)
plt.close(fig)

# --- BIEU DO 4: Phan phoi Jitter do tre tung frame (15 MHz, 64 KB JPEG) ---
dma_csv = pd.read_csv(os.path.join(BASE_DIR, "kb2_jpeg_dma_15mhz_c65536.csv"))
cpu_csv = pd.read_csv(os.path.join(BASE_DIR, "kb2_jpeg_cpu_15mhz_c65536.csv"))
fig, axes = plt.subplots(1, 2, figsize=(12, 4.2))
axes[0].plot(dma_csv["idx"], dma_csv["xfer_ms"], label="DMA", color="#1f77b4", linewidth=1.5)
axes[0].plot(cpu_csv["idx"], cpu_csv["xfer_ms"], label="CPU", color="#d62728", linewidth=1.5)
axes[0].set_title("Do tre tung frame (JPEG 15 MHz, 64 KB)")
axes[0].set_xlabel("Frame index"); axes[0].set_ylabel("Transfer time (ms)"); axes[0].legend()

axes[1].boxplot([dma_csv["xfer_ms"], cpu_csv["xfer_ms"]], labels=["DMA", "CPU"], patch_artist=True)
axes[1].set_title("Phan phoi & Do on dinh (Jitter) do tre")
axes[1].set_ylabel("Transfer time (ms)")

fig.tight_layout()
fig.savefig(os.path.join(CHART_DIR, "latency_jitter_15mhz_64kb.png"), dpi=300)
plt.close(fig)

print(f"\nDa luu bang tong hop: {summary_csv}")
print(f"Da luu 4 bieu do 300 DPI tai: {CHART_DIR}")
