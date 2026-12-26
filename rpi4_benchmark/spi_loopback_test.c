#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/spi/spidev.h>
#include <time.h>

static int run_test(int fd, uint32_t speed_hz, size_t len)
{
    uint8_t *tx = malloc(len);
    uint8_t *rx = calloc(1, len);
    if (!tx || !rx) { perror("malloc"); return -1; }

    for (size_t i = 0; i < len; i++) tx[i] = (uint8_t)((i * 37 + 13) & 0xFF);

    struct spi_ioc_transfer tr = {
        .tx_buf = (unsigned long)tx,
        .rx_buf = (unsigned long)rx,
        .len = (uint32_t)len,
        .speed_hz = speed_hz,
        .bits_per_word = 8,
    };

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    int ret = ioctl(fd, SPI_IOC_MESSAGE(1), &tr);
    clock_gettime(CLOCK_MONOTONIC, &t1);

    if (ret < 0) {
        perror("SPI_IOC_MESSAGE");
        free(tx); free(rx);
        return -1;
    }

    int ok = (memcmp(tx, rx, len) == 0);
    double ms = (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) * 1e-6;
    double mbps = (len / (1024.0 * 1024.0)) / (ms / 1000.0);

    printf("Speed=%2u MHz | Size=%5zu B | Time=%6.3f ms | Throughput=%5.2f MB/s | %s\n",
           speed_hz / 1000000U, len, ms, mbps, ok ? "PASS" : "FAIL");

    free(tx); free(rx);
    return ok ? 0 : -1;
}

int main(void)
{
    int fd = open("/dev/spidev0.0", O_RDWR);
    if (fd < 0) { perror("open /dev/spidev0.0"); return 1; }

    uint8_t mode = SPI_MODE_0, bits = 8;
    ioctl(fd, SPI_IOC_WR_MODE, &mode);
    ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bits);

    uint32_t speeds[] = {5000000, 10000000, 20000000, 25000000};
    size_t sizes[] = {64, 4096, 65536};

    for (int s = 0; s < 4; s++) {
        for (int l = 0; l < 3; l++) {
            run_test(fd, speeds[s], sizes[l]);
        }
    }
    close(fd);
    return 0;
}
