#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/spi/spidev.h>

int main(void) {
    int fd = open("/dev/spidev0.0", O_RDWR);
    if (fd < 0) { perror("open"); return 1; }
    uint8_t mode = SPI_MODE_0, bits = 8;
    ioctl(fd, SPI_IOC_WR_MODE, &mode);
    ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bits);

    uint32_t speeds[] = {1000000, 5000000, 10000000, 20000000};
    size_t len = 4096;
    uint8_t *tx = malloc(len), *rx = calloc(1, len);
    for (size_t i = 0; i < len; i++) tx[i] = (uint8_t)((i * 37 + 13) & 0xFF);

    for (int s = 0; s < 4; s++) {
        struct spi_ioc_transfer tr = {
            .tx_buf = (unsigned long)tx, .rx_buf = (unsigned long)rx,
            .len = len, .speed_hz = speeds[s], .bits_per_word = 8
        };
        ioctl(fd, SPI_IOC_MESSAGE(1), &tr);
        size_t err = 0, first = 0;
        for (size_t i = 0; i < len; i++) {
            if (tx[i] != rx[i]) { if (!err) first = i; err++; }
        }
        printf("%2u MHz | err=%4zu/%zu | first@%zu: tx=0x%02X rx=0x%02X\n",
               speeds[s]/1000000, err, len, first, tx[first], rx[first]);
    }
    free(tx); free(rx); close(fd);
    return 0;
}
