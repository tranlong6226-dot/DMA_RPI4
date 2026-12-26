#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#define POOL_SIZE (32UL * 1024UL * 1024UL)

static inline double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

int main(int argc, char **argv) {
    const char *csv_path = (argc > 1) ? argv[1] : "kb5_cpu_memcpy.csv";
    const size_t sizes[] = {64, 256, 1024, 4096, 16384, 65536, 524288, 4194304};
    const int n_sizes = (int)(sizeof(sizes) / sizeof(sizes[0]));

    uint8_t *src_pool = NULL, *dst_pool = NULL;
    if (posix_memalign((void **)&src_pool, 64, POOL_SIZE) != 0 ||
        posix_memalign((void **)&dst_pool, 64, POOL_SIZE) != 0) {
        perror("posix_memalign");
        return 1;
    }

    memset(src_pool, 0x5A, POOL_SIZE);
    memset(dst_pool, 0x00, POOL_SIZE);

    FILE *fp = fopen(csv_path, "w");
    if (!fp) { perror("fopen"); return 1; }
    fprintf(fp, "size_B,warm_iters,warm_us,warm_MBps,cold_iters,cold_us,cold_MBps\n");

    printf("%-10s | %-12s | %-12s | %-12s | %-12s\n",
           "Size (B)", "Warm (us)", "Warm (MB/s)", "Cold (us)", "Cold (MB/s)");
    printf("--------------------------------------------------------------------\n");

    for (int i = 0; i < n_sizes; i++) {
        size_t sz = sizes[i];
        int warm_iters = (sz <= 1024) ? 500000 :
                         (sz <= 16384) ? 100000 :
                         (sz <= 65536) ? 20000 :
                         (sz <= 524288) ? 2000 : 200;
        int cold_iters = (sz <= 4096) ? 200000 :
                         (sz <= 16384) ? 50000 :
                         (sz <= 65536) ? 10000 :
                         (sz <= 524288) ? 1000 : 150;

        memcpy(dst_pool, src_pool, sz);
        double t0 = now_sec();
        for (int k = 0; k < warm_iters; k++) {
            memcpy(dst_pool, src_pool, sz);
            __asm__ volatile("" : : "r"(dst_pool) : "memory");
        }
        double t1 = now_sec();
        double warm_s = t1 - t0;
        double warm_us = (warm_s * 1e6) / (double)warm_iters;
        double warm_mbps = ((double)sz * (double)warm_iters / (1024.0 * 1024.0)) / warm_s;

        size_t stride = (sz < 4096) ? 4096 : sz;
        size_t slots = POOL_SIZE / stride;
        size_t idx = 0;
        t0 = now_sec();
        for (int k = 0; k < cold_iters; k++) {
            size_t off = idx * stride;
            memcpy(dst_pool + off, src_pool + off, sz);
            __asm__ volatile("" : : "r"(dst_pool + off) : "memory");
            idx = (idx + 1 == slots) ? 0 : (idx + 1);
        }
        t1 = now_sec();
        double cold_s = t1 - t0;
        double cold_us = (cold_s * 1e6) / (double)cold_iters;
        double cold_mbps = ((double)sz * (double)cold_iters / (1024.0 * 1024.0)) / cold_s;

        printf("%-10zu | %-12.3f | %-12.2f | %-12.3f | %-12.2f\n",
               sz, warm_us, warm_mbps, cold_us, cold_mbps);
        fprintf(fp, "%zu,%d,%.4f,%.2f,%d,%.4f,%.2f\n",
                sz, warm_iters, warm_us, warm_mbps, cold_iters, cold_us, cold_mbps);
    }

    fclose(fp);
    free(src_pool);
    free(dst_pool);
    printf("\nDa luu CSV: %s\n", csv_path);
    return 0;
}
