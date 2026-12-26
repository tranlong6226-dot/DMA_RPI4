#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/spi/spidev.h>
#include <gpiod.h>
#include "../common/protocol.h"

#define DRDY_GPIO   25
#define SPI_SPEED   5000000U
#define CHUNK_SIZE  SPI_DEFAULT_CHUNK_SIZE

static int wait_drdy_high(struct gpiod_line *line, int timeout_ms)
{
    int elapsed_us = 0;
    while (gpiod_line_get_value(line) == 0) {
        usleep(50);
        elapsed_us += 50;
        if (elapsed_us >= timeout_ms * 1000) return -1;
    }
    return 0;
}

int main(void)
{
    int fd = open("/dev/spidev0.0", O_RDWR);
    if (fd < 0) { perror("open spidev"); return 1; }
    uint8_t mode = SPI_MODE_0, bits = 8;
    ioctl(fd, SPI_IOC_WR_MODE, &mode);
    ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bits);

    struct gpiod_chip *chip = gpiod_chip_open_by_name("gpiochip0");
    struct gpiod_line *drdy = gpiod_chip_get_line(chip, DRDY_GPIO);
    if (!chip || !drdy || gpiod_line_request_input(drdy, "spi_test") < 0) {
        fprintf(stderr, "Khong mo duoc GPIO %d\n", DRDY_GPIO);
        return 1;
    }

    printf("Dang cho DATA_READY (GPIO 25) tu ESP32-P4...\n");
    if (wait_drdy_high(drdy, 5000) < 0) {
        fprintf(stderr, "Timeout! Khong thay DATA_READY len HIGH.\n");
        return 1;
    }

    // 1. Đọc Header 64 bytes
    uint8_t tx_hdr[SPI_HEADER_WIRE_SIZE] = {0};
    uint8_t rx_hdr[SPI_HEADER_WIRE_SIZE] = {0};
    struct spi_ioc_transfer tr_hdr = {
        .tx_buf = (unsigned long)tx_hdr,
        .rx_buf = (unsigned long)rx_hdr,
        .len = SPI_HEADER_WIRE_SIZE,
        .speed_hz = SPI_SPEED,
        .bits_per_word = 8,
    };
    ioctl(fd, SPI_IOC_MESSAGE(1), &tr_hdr);

    spi_frame_header_t *hdr = (spi_frame_header_t *)rx_hdr;
    printf("Header: magic=0x%04X | id=%u | fmt=%u | len=%u B | crc=0x%04X\n",
           hdr->magic, hdr->frame_id, hdr->format, hdr->payload_len, hdr->crc16);

    if (hdr->magic != SPI_FRAME_MAGIC || hdr->payload_len == 0 || hdr->payload_len > 2 * 1024 * 1024) {
        fprintf(stderr, "Header sai dinh dang! Kiem tra lai day MISO/SCLK/CS.\n");
        return 1;
    }

    // 2. Đọc lần lượt các chunk payload
    uint32_t total_chunks = (hdr->payload_len + CHUNK_SIZE - 1) / CHUNK_SIZE;
    uint8_t *img = malloc(total_chunks * CHUNK_SIZE);
    uint8_t *dummy_tx = calloc(1, CHUNK_SIZE);

    for (uint32_t c = 0; c < total_chunks; c++) {
        if (wait_drdy_high(drdy, 2000) < 0) {
            fprintf(stderr, "Timeout tai chunk %u/%u\n", c, total_chunks);
            return 1;
        }
        struct spi_ioc_transfer tr = {
            .tx_buf = (unsigned long)dummy_tx,
            .rx_buf = (unsigned long)(img + c * CHUNK_SIZE),
            .len = CHUNK_SIZE,
            .speed_hz = SPI_SPEED,
            .bits_per_word = 8,
        };
        ioctl(fd, SPI_IOC_MESSAGE(1), &tr);
    }

    // 3. Kiểm tra CRC16 và lưu ảnh JPEG
    uint16_t calc_crc = spi_calc_crc16(img, hdr->payload_len);
    printf("CRC tinh lai = 0x%04X -> %s\n", calc_crc,
           (calc_crc == hdr->crc16) ? "KHOP 100% (PASS)" : "LOI CRC (FAIL)");

    if (calc_crc == hdr->crc16 && hdr->format == CAM_FMT_JPEG) {
        FILE *f = fopen("frame_test.jpg", "wb");
        fwrite(img, 1, hdr->payload_len, f);
        fclose(f);
        printf("Da luu anh thanh cong vao frame_test.jpg\n");
    }

    free(img); free(dummy_tx);
    gpiod_line_release(drdy); gpiod_chip_close(chip); close(fd);
    return 0;
}
