#define _GNU_SOURCE
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <getopt.h>
#include <time.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <linux/spi/spidev.h>
#include <gpiod.h>
#include "../common/protocol.h"

#define DRDY_GPIO        25
#define CPU_SUB_LEN      64      // < 96 bytes -> ép spi-bcm2835 chạy CPU FIFO polling
#define MAX_SUB_PER_CALL 256     // 256 * 64 B = 16384 B mỗi ioctl (an toàn dưới giới hạn IOC_SIZE)

typedef struct {
    unsigned long long user, nice, sys, idle, iowait, irq, softirq, steal;
} cpu_stat_t;

typedef struct {
    unsigned long long spi_irqs;
    unsigned long long dma_irqs;
} irq_stat_t;

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

static int read_cpu_stat(cpu_stat_t *st)
{
    FILE *f = fopen("/proc/stat", "r");
    if (!f) return -1;
    int ret = fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
                     &st->user, &st->nice, &st->sys, &st->idle,
                     &st->iowait, &st->irq, &st->softirq, &st->steal);
    fclose(f);
    return (ret >= 7) ? 0 : -1;
}

static void read_irq_stat(irq_stat_t *st)
{
    st->spi_irqs = 0;
    st->dma_irqs = 0;
    FILE *f = fopen("/proc/interrupts", "r");
    if (!f) return;

    char line[512];
    while (fgets(line, sizeof(line), f)) {
        int is_spi = (strstr(line, "spi") != NULL);
        int is_dma = (strstr(line, "DMA") != NULL || strstr(line, "dma") != NULL);
        if (!is_spi && !is_dma) continue;

        char *p = strchr(line, ':');
        if (!p) continue;
        p++;
        unsigned long long c0 = 0, c1 = 0, c2 = 0, c3 = 0;
        int n = sscanf(p, "%llu %llu %llu %llu", &c0, &c1, &c2, &c3);
        unsigned long long sum = 0;
        if (n >= 1) sum += c0;
        if (n >= 2) sum += c1;
        if (n >= 3) sum += c2;
        if (n >= 4) sum += c3;

        if (is_spi) st->spi_irqs += sum;
        if (is_dma) st->dma_irqs += sum;
    }
    fclose(f);
}

static int wait_drdy_high(struct gpiod_line *line, int timeout_ms, int poll_us)
{
    double t0 = now_ms();
    while (gpiod_line_get_value(line) == 0) {
        if (now_ms() - t0 >= timeout_ms) return -1;
        usleep(poll_us);
    }
    return 0;
}

static int spi_transfer_chunk(int fd, uint8_t *tx, uint8_t *rx,
                              uint32_t len, uint32_t speed_hz, int use_cpu_mode)
{
    if (!use_cpu_mode) {
        struct spi_ioc_transfer tr = {
            .tx_buf = (unsigned long)tx,
            .rx_buf = (unsigned long)rx,
            .len = len,
            .speed_hz = speed_hz,
            .bits_per_word = 8,
            .cs_change = 0,
        };
        return ioctl(fd, SPI_IOC_MESSAGE(1), &tr);
    }

    // Chế độ CPU: chia nhỏ thành các sub-transfer 64B, giữ CS LOW xuyên suốt chunk
    struct spi_ioc_transfer trs[MAX_SUB_PER_CALL];
    uint32_t offset = 0;
    while (offset < len) {
        uint32_t batch = 0;
        while (offset < len && batch < MAX_SUB_PER_CALL) {
            uint32_t sub_len = (len - offset > CPU_SUB_LEN) ? CPU_SUB_LEN : (len - offset);
            memset(&trs[batch], 0, sizeof(struct spi_ioc_transfer));
            trs[batch].tx_buf = (unsigned long)(tx + offset);
            trs[batch].rx_buf = (unsigned long)(rx + offset);
            trs[batch].len = sub_len;
            trs[batch].speed_hz = speed_hz;
            trs[batch].bits_per_word = 8;
            trs[batch].cs_change = 0;
            offset += sub_len;
            batch++;
        }
        // Nếu chunk còn batch tiếp theo, giữ CS active sau ioctl này
        if (offset < len) {
            trs[batch - 1].cs_change = 1;
        }
        if (ioctl(fd, SPI_IOC_MESSAGE(batch), trs) < 0) {
            return -1;
        }
    }
    return 0;
}

static int cmp_double(const void *a, const void *b)
{
    double da = *(const double *)a, db = *(const double *)b;
    return (da > db) - (da < db);
}

int main(int argc, char **argv)
{
    int use_cpu_mode = 0;
    uint32_t speed_hz = 10000000U;
    uint32_t chunk_size = SPI_DEFAULT_CHUNK_SIZE;
    int num_frames = 100;
    const char *csv_path = NULL;

    int opt;
    while ((opt = getopt(argc, argv, "m:s:c:n:o:")) != -1) {
        switch (opt) {
            case 'm': use_cpu_mode = (strcmp(optarg, "cpu") == 0); break;
            case 's': speed_hz = (uint32_t)strtoul(optarg, NULL, 10); break;
            case 'c': chunk_size = (uint32_t)strtoul(optarg, NULL, 10); break;
            case 'n': num_frames = atoi(optarg); break;
            case 'o': csv_path = optarg; break;
            default:
                fprintf(stderr, "Usage: %s [-m dma|cpu] [-s speed_hz] [-c chunk_size] [-n frames] [-o out.csv]\n", argv[0]);
                return 1;
        }
    }

    if (chunk_size < 64 || chunk_size > SPI_MAX_CHUNK_SIZE || (chunk_size % 4 != 0)) {
        fprintf(stderr, "chunk_size phai trong [64..%u] va chia het cho 4\n", SPI_MAX_CHUNK_SIZE);
        return 1;
    }

    int fd = open("/dev/spidev0.0", O_RDWR);
    if (fd < 0) { perror("open spidev"); return 1; }
    uint8_t mode = SPI_MODE_0, bits = 8;
    ioctl(fd, SPI_IOC_WR_MODE, &mode);
    ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bits);

    struct gpiod_chip *chip = gpiod_chip_open_by_name("gpiochip0");
    struct gpiod_line *drdy = gpiod_chip_get_line(chip, DRDY_GPIO);
    if (!chip || !drdy || gpiod_line_request_input(drdy, "spi_bench") < 0) {
        fprintf(stderr, "Khong mo duoc GPIO %d\n", DRDY_GPIO);
        return 1;
    }

    FILE *csv = NULL;
    if (csv_path) {
        csv = fopen(csv_path, "w");
        if (csv) {
            fprintf(csv, "idx,frame_id,format,payload_bytes,xfer_ms,frame_ms,throughput_MBps,crc_ok\n");
        }
    }

    uint8_t *img_buf = malloc(2 * 1024 * 1024);
    uint8_t *dummy_tx = calloc(1, chunk_size);
    double *xfer_list = malloc(sizeof(double) * num_frames);
    if (!img_buf || !dummy_tx || !xfer_list) {
        fprintf(stderr, "Khong du RAM\n");
        return 1;
    }

    // Gói Header TX mang yêu cầu đổi chunk_size (magic 0xCC 0x33)
    uint8_t tx_hdr[SPI_HEADER_WIRE_SIZE] = {0};
    uint8_t rx_hdr[SPI_HEADER_WIRE_SIZE] = {0};
    tx_hdr[0] = 0xCC;
    tx_hdr[1] = 0x33;
    tx_hdr[2] = (uint8_t)(chunk_size & 0xFF);
    tx_hdr[3] = (uint8_t)((chunk_size >> 8) & 0xFF);
    tx_hdr[4] = (uint8_t)((chunk_size >> 16) & 0xFF);
    tx_hdr[5] = (uint8_t)((chunk_size >> 24) & 0xFF);

    printf("=== SPI BENCHMARK: mode=%s | speed=%.1f MHz | chunk=%u B | frames=%d ===\n",
           use_cpu_mode ? "CPU" : "DMA", speed_hz / 1e6, chunk_size, num_frames);

    cpu_stat_t cpu_start, cpu_end;
    irq_stat_t irq_start, irq_end;
    read_cpu_stat(&cpu_start);
    read_irq_stat(&irq_start);

    double bench_t0 = now_ms();
    double prev_frame_t = bench_t0;
    uint64_t total_bytes = 0;
    double total_xfer_ms = 0.0;
    int crc_ok_cnt = 0, crc_err_cnt = 0, hdr_err_cnt = 0, valid_cnt = 0;

    for (int i = 0; i < num_frames; i++) {
        if (wait_drdy_high(drdy, 5000, 200) < 0) {
            fprintf(stderr, "[Frame %d] Timeout cho Header DRDY\n", i);
            break;
        }

        double t_xfer_start = now_ms();

        // 1. Đọc Header 64 bytes
        struct spi_ioc_transfer tr_hdr = {
            .tx_buf = (unsigned long)tx_hdr,
            .rx_buf = (unsigned long)rx_hdr,
            .len = SPI_HEADER_WIRE_SIZE,
            .speed_hz = speed_hz,
            .bits_per_word = 8,
        };
        if (ioctl(fd, SPI_IOC_MESSAGE(1), &tr_hdr) < 0) {
            perror("ioctl hdr");
            break;
        }

        spi_frame_header_t *hdr = (spi_frame_header_t *)rx_hdr;
        if (hdr->magic != SPI_FRAME_MAGIC || hdr->payload_len == 0 || hdr->payload_len > 2 * 1024 * 1024) {
            hdr_err_cnt++;
            fprintf(stderr, "[Frame %d] Header loi: magic=0x%04X len=%u\n", i, hdr->magic, hdr->payload_len);
            continue;
        }

        // 2. Đọc lần lượt các chunk payload
        uint32_t total_chunks = (hdr->payload_len + chunk_size - 1) / chunk_size;
        int chunk_fail = 0;
        for (uint32_t c = 0; c < total_chunks; c++) {
            if (wait_drdy_high(drdy, 2000, 20) < 0) {
                fprintf(stderr, "[Frame %d] Timeout chunk %u/%u\n", i, c, total_chunks);
                chunk_fail = 1;
                break;
            }
            if (spi_transfer_chunk(fd, dummy_tx, img_buf + c * chunk_size,
                                   chunk_size, speed_hz, use_cpu_mode) < 0) {
                perror("spi_transfer_chunk");
                chunk_fail = 1;
                break;
            }
        }
        if (chunk_fail) continue;

        double t_xfer_end = now_ms();
        double xfer_ms = t_xfer_end - t_xfer_start;
        double frame_ms = t_xfer_end - prev_frame_t;
        prev_frame_t = t_xfer_end;

        uint16_t calc_crc = spi_calc_crc16(img_buf, hdr->payload_len);
        int crc_ok = (calc_crc == hdr->crc16);
        if (crc_ok) crc_ok_cnt++; else crc_err_cnt++;

        double tp_MBps = ((double)hdr->payload_len / (1024.0 * 1024.0)) / (xfer_ms / 1000.0);
        total_bytes += hdr->payload_len;
        total_xfer_ms += xfer_ms;
        xfer_list[valid_cnt++] = xfer_ms;

        if (csv) {
            fprintf(csv, "%d,%u,%u,%u,%.3f,%.3f,%.3f,%d\n",
                    i, hdr->frame_id, hdr->format, hdr->payload_len,
                    xfer_ms, frame_ms, tp_MBps, crc_ok);
        }
    }

    double bench_total_s = (now_ms() - bench_t0) / 1000.0;
    read_cpu_stat(&cpu_end);
    read_irq_stat(&irq_end);

    // Tính CPU usage (%)
    unsigned long long d_user = cpu_end.user - cpu_start.user;
    unsigned long long d_nice = cpu_end.nice - cpu_start.nice;
    unsigned long long d_sys  = cpu_end.sys  - cpu_start.sys;
    unsigned long long d_idle = cpu_end.idle - cpu_start.idle;
    unsigned long long d_iow  = cpu_end.iowait - cpu_start.iowait;
    unsigned long long d_irq  = cpu_end.irq  - cpu_start.irq;
    unsigned long long d_sirq = cpu_end.softirq - cpu_start.softirq;
    unsigned long long d_tot  = d_user + d_nice + d_sys + d_idle + d_iow + d_irq + d_sirq;

    double cpu_total_pct = d_tot ? 100.0 * (double)(d_tot - d_idle - d_iow) / (double)d_tot : 0.0;
    double cpu_sys_pct   = d_tot ? 100.0 * (double)(d_sys + d_irq + d_sirq) / (double)d_tot : 0.0;

    // Tính Latency Avg / P95 / Max
    double lat_avg = 0, lat_p95 = 0, lat_max = 0, avg_tp = 0, fps = 0;
    if (valid_cnt > 0) {
        qsort(xfer_list, valid_cnt, sizeof(double), cmp_double);
        lat_avg = total_xfer_ms / valid_cnt;
        lat_p95 = xfer_list[(int)(0.95 * (valid_cnt - 1))];
        lat_max = xfer_list[valid_cnt - 1];
        avg_tp  = ((double)total_bytes / (1024.0 * 1024.0)) / (total_xfer_ms / 1000.0);
        fps     = (double)valid_cnt / bench_total_s;
    }

    printf("\n--- KET QUA TONG HOP ---\n");
    printf("Frames hop le   : %d/%d (CRC PASS=%d, CRC ERR=%d, HDR ERR=%d)\n",
           valid_cnt, num_frames, crc_ok_cnt, crc_err_cnt, hdr_err_cnt);
    printf("FPS thuc te     : %.2f fps (tong thoi gian %.2f s)\n", fps, bench_total_s);
    printf("Băng thông SPI  : %.3f MB/s (Hieu suat %.1f%% so voi tran %.3f MB/s)\n",
           avg_tp, (avg_tp / (speed_hz / 8.0 / (1024.0 * 1024.0))) * 100.0,
           speed_hz / 8.0 / (1024.0 * 1024.0));
    printf("Do tre truyen   : Avg=%.2f ms | P95=%.2f ms | Max=%.2f ms\n", lat_avg, lat_p95, lat_max);
    printf("Tai CPU Pi 4    : Total=%.2f%% | Kernel(sys+irq)=%.2f%%\n", cpu_total_pct, cpu_sys_pct);
    printf("So ngat (delta) : SPI_IRQ=%llu | DMA_IRQ=%llu\n",
           irq_end.spi_irqs - irq_start.spi_irqs,
           irq_end.dma_irqs - irq_start.dma_irqs);
    if (csv_path) printf("Da luu CSV      : %s\n", csv_path);

    if (csv) fclose(csv);
    free(img_buf); free(dummy_tx); free(xfer_list);
    gpiod_line_release(drdy); gpiod_chip_close(chip); close(fd);
    return 0;
}
