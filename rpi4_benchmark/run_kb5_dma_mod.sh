#!/bin/bash
set -euo pipefail

MOD="$HOME/spi_cam_benchmark/rpi4_benchmark/kb5_mod/dma_m2m_bench.ko"
OUT="$HOME/spi_cam_benchmark/results/kb5_dma_m2m.csv"
echo "engine,channel,size_B,iters,verify_err,dma_us,dma_MBps" > "$OUT"

sudo rmmod dma_m2m_bench 2>/dev/null || true

for ENG_CH in "STD_DMA:dma0chan3" "DMA4_40BIT:dma1chan0"; do
    ENG="${ENG_CH%%:*}"
    CH="${ENG_CH##*:}"
    echo ""
    echo "=== QUET $ENG ($CH) ==="
    for PAIR in "64:500" "256:500" "1024:500" "4096:500" "16384:300" "65536:200" "524288:100" "4194304:50"; do
        SZ="${PAIR%%:*}"
        IT="${PAIR##*:}"
        sudo insmod "$MOD" chan_name="$CH" buf_size="$SZ" iterations="$IT"
        sudo rmmod dma_m2m_bench

        RAW=$(sudo dmesg | grep "KB5_RES:" | tail -n 1 | sed 's/.*KB5_RES://')
        PARSED=$(echo "$RAW" | awk -F',' -v eng="$ENG" '{
            ch=$1; sz=$2; it=$3; err=$4; ns=$5;
            us = (ns / 1000.0) / it;
            mbps = (sz * it / 1048576.0) / (ns / 1e9);
            printf "%s,%s,%s,%s,%s,%.3f,%.2f\n", eng, ch, sz, it, err, us, mbps;
        }')
        echo "$PARSED" | tee -a "$OUT"
    done
done

echo ""
echo "=== HOAN TAT KB5 DMA M2M ==="
column -t -s',' "$OUT"
