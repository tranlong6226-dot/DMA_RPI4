#!/bin/bash

BIN=~/spi_cam_benchmark/rpi4_benchmark/spi_bench
OUT=~/spi_cam_benchmark/results
LOG=$OUT/summary_rgb565.log

mkdir -p "$OUT"
echo performance | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor > /dev/null
echo "=== BAT DAU BENCHMARK RGB565 ($(date)) ===" | tee "$LOG"

for SPEED in 10000000 20000000; do
    MHZ=$((SPEED / 1000000))
    for CHUNK in 4096 65536; do
        for MODE in dma cpu; do
            echo -e "\n[KB3] mode=$MODE speed=${MHZ}MHz chunk=${CHUNK}" | tee -a "$LOG"
            sudo "$BIN" -m "$MODE" -s "$SPEED" -c "$CHUNK" -n 30 \
                -o "$OUT/kb3_rgb565_${MODE}_${MHZ}mhz_c${CHUNK}.csv" 2>&1 | tee -a "$LOG"
            sleep 1
        done
    done
done

echo -e "\n=== HOAN TAT KB3 ($(date)) ===" | tee -a "$LOG"
