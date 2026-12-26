#!/bin/bash
set -u

BENCH="$HOME/spi_cam_benchmark/rpi4_benchmark/spi_bench"
RES="$HOME/spi_cam_benchmark/results"
LOG="$RES/summary_stress.log"
mkdir -p "$RES"
: > "$LOG"

log_temp() {
    local t
    t=$(awk '{printf "%.1f", $1/1000}' /sys/class/thermal/thermal_zone0/temp)
    echo "[TEMP] ${t} C" | tee -a "$LOG"
}

echo "=== BAT DAU KB4: CPU CONTENTION BENCHMARK ($(date)) ===" | tee -a "$LOG"

# ==========================================================
# PHAN KB4-A: Do hieu nang SPI duoi tai CPU 100% (4 nhan)
# ==========================================================
for MHZ in 20 25; do
    SPD=$((MHZ * 1000000))
    for MODE in dma cpu; do
        echo "" | tee -a "$LOG"
        echo "=== [KB4A] mode=${MODE} speed=${MHZ}MHz chunk=4096 (UNDER 100% CPU STRESS) ===" | tee -a "$LOG"
        log_temp

        # Bat tai 100% 4 nhan truoc khi chay SPI
        stress-ng --cpu 4 --cpu-method matrixprod --timeout 35s >/dev/null 2>&1 &
        STRESS_PID=$!
        sleep 2

        sudo "$BENCH" -m "$MODE" -s "$SPD" -c 4096 -n 100 \
            -o "$RES/kb4a_stress_${MODE}_${MHZ}mhz_c4096.csv" 2>&1 | tee -a "$LOG"

        # Dung stress-ng sau khi spi_bench da ket thuc sach se
        kill -TERM "$STRESS_PID" 2>/dev/null || true
        wait "$STRESS_PID" 2>/dev/null || true
        sleep 5
    done
done

# ==========================================================
# PHAN KB4-B: Do hieu nang tinh toan CPU (bogo ops/s) trong 15s
# ==========================================================
echo "" | tee -a "$LOG"
echo "=== [KB4B] BASELINE (NO SPI) ===" | tee -a "$LOG"
log_temp
stress-ng --cpu 4 --cpu-method matrixprod --timeout 15s --metrics-brief 2>&1 | tee -a "$LOG"
sleep 5

for MHZ in 20 25; do
    SPD=$((MHZ * 1000000))
    for MODE in dma cpu; do
        echo "" | tee -a "$LOG"
        echo "=== [KB4B] WITH_${MODE^^}_${MHZ}MHZ ===" | tee -a "$LOG"
        log_temp

        # Chay 400 frame (~23-38s) de bao trum tron ven cua so 15s cua stress-ng
        sudo "$BENCH" -m "$MODE" -s "$SPD" -c 4096 -n 400 >/dev/null 2>&1 &
        SPI_PID=$!
        sleep 2

        stress-ng --cpu 4 --cpu-method matrixprod --timeout 15s --metrics-brief 2>&1 | tee -a "$LOG"

        # Bat buoc cho spi_bench ket thuc tu nhien de giu dong bo voi ESP32-P4
        wait "$SPI_PID"
        sleep 5
    done
done

echo "" | tee -a "$LOG"
echo "=== HOAN TAT KB4 ($(date)) ===" | tee -a "$LOG"
