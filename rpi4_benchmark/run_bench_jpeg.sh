#!/bin/bash

BIN=~/spi_cam_benchmark/rpi4_benchmark/spi_bench
OUT=~/spi_cam_benchmark/results
LOG=$OUT/summary_jpeg.log

mkdir -p "$OUT"
echo performance | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor > /dev/null
echo "=== BAT DAU BENCHMARK JPEG ($(date)) ===" | tee "$LOG"

echo -e "\n>>> KICH BAN 1: QUET TAN SO SPI (chunk=4096 B, 100 frames) <<<" | tee -a "$LOG"
for SPEED in 5000000 10000000 15000000 20000000 25000000; do
    MHZ=$((SPEED / 1000000))
    for MODE in dma cpu; do
        echo -e "\n[KB1] mode=$MODE speed=${MHZ}MHz chunk=4096" | tee -a "$LOG"
        sudo "$BIN" -m "$MODE" -s "$SPEED" -c 4096 -n 100 \
            -o "$OUT/kb1_jpeg_${MODE}_${MHZ}mhz_c4096.csv" 2>&1 | tee -a "$LOG"
        sleep 1
    done
done

echo -e "\n>>> KICH BAN 2: QUET KICH THUOC CHUNK (speed=15 MHz, 100 frames) <<<" | tee -a "$LOG"
for CHUNK in 512 1024 4096 16384 65536; do
    for MODE in dma cpu; do
        echo -e "\n[KB2] mode=$MODE speed=15MHz chunk=${CHUNK}" | tee -a "$LOG"
        sudo "$BIN" -m "$MODE" -s 15000000 -c "$CHUNK" -n 100 \
            -o "$OUT/kb2_jpeg_${MODE}_15mhz_c${CHUNK}.csv" 2>&1 | tee -a "$LOG"
        sleep 1
    done
done

echo -e "\n=== HOAN TAT KB1 & KB2 ($(date)) ===" | tee -a "$LOG"
