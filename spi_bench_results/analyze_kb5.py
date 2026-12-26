import os
import pandas as pd
import numpy as np
import matplotlib.pyplot as plt

BASE_DIR = os.path.expanduser("~/Downloads/spi_bench_results")
CHART_DIR = os.path.join(BASE_DIR, "charts")
os.makedirs(CHART_DIR, exist_ok=True)

cpu = pd.read_csv(os.path.join(BASE_DIR, "kb5_cpu_memcpy.csv"))
dma = pd.read_csv(os.path.join(BASE_DIR, "kb5_dma_m2m.csv"))
std_dma = dma[dma["engine"] == "STD_DMA"].sort_values("size_B")
dma4    = dma[dma["engine"] == "DMA4_40BIT"].sort_values("size_B")

sizes = cpu["size_B"].values
labels = [f"{s//1048576}MB" if s >= 1048576 else (f"{s//1024}KB" if s >= 1024 else f"{s}B") for s in sizes]
x = np.arange(len(sizes))

plt.rcParams.update({"font.size": 10, "axes.grid": True, "grid.alpha": 0.35})
fig, axes = plt.subplots(1, 2, figsize=(14, 5))

# 1. Bang thong M2M (MB/s)
axes[0].plot(x, cpu["warm_MBps"], "r--s", linewidth=1.8, label="CPU memcpy (Cache-warm)")
axes[0].plot(x, cpu["cold_MBps"], "r-o",  linewidth=2.2, label="CPU memcpy (Cache-cold / RAM)")
axes[0].plot(x, std_dma["dma_MBps"], "b-^", linewidth=2.0, label="BCM2711 Standard DMA (32-bit)")
axes[0].plot(x, dma4["dma_MBps"],    "g-D", linewidth=2.2, label="BCM2711 DMA4 (40-bit)")
axes[0].set_yscale("log")
axes[0].set_xticks(x); axes[0].set_xticklabels(labels)
axes[0].set_xlabel("Kich thuoc khoi du lieu"); axes[0].set_ylabel("Bang thong (MB/s, thang Log)")
axes[0].set_title("KB5: Bang thong Memory-to-Memory (DMA vs CPU)")
axes[0].legend()

# 2. Do tre moi lan copy (us)
axes[1].plot(x, cpu["warm_us"], "r--s", linewidth=1.8, label="CPU memcpy (Cache-warm)")
axes[1].plot(x, cpu["cold_us"], "r-o",  linewidth=2.2, label="CPU memcpy (Cache-cold)")
axes[1].plot(x, std_dma["dma_us"], "b-^", linewidth=2.0, label="Standard DMA (32-bit)")
axes[1].plot(x, dma4["dma_us"],    "g-D", linewidth=2.2, label="DMA4 (40-bit)")
axes[1].set_yscale("log")
axes[1].set_xticks(x); axes[1].set_xticklabels(labels)
axes[1].set_xlabel("Kich thuoc khoi du lieu"); axes[1].set_ylabel("Thoi gian truyen (us, thang Log)")
axes[1].set_title("KB5: Do tre & Chi phi khoi tao Control Block (Overhead)")
axes[1].legend()

fig.tight_layout()
out_png = os.path.join(CHART_DIR, "kb5_m2m_crossover.png")
fig.savefig(out_png, dpi=300)
plt.close(fig)
print(f"Da luu bieu do KB5: {out_png}")
