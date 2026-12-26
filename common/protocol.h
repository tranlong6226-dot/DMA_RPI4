#ifndef SPI_CAM_PROTOCOL_H
#define SPI_CAM_PROTOCOL_H

#include <stdint.h>
#include <stddef.h>

#define SPI_FRAME_MAGIC          0xAA55U
#define SPI_HEADER_WIRE_SIZE     64U       // Căn lề 64B tối ưu cho DMA/Cache ESP32-P4
#define SPI_DEFAULT_CHUNK_SIZE   4096U     // Mặc định 4 KB (> ngưỡng 96B -> chạy DMA)
#define SPI_MAX_CHUNK_SIZE       65536U    // Giới hạn tối đa spidev.bufsiz

typedef enum {
    CAM_FMT_JPEG   = 0,
    CAM_FMT_RGB565 = 1
} cam_pixel_format_t;

// Struct 16 bytes (căn lề 4-byte, little-endian trên cả RISC-V ESP32-P4 và ARM64 RPi 4)
typedef struct __attribute__((packed, aligned(4))) {
    uint16_t magic;            // Luôn là 0xAA55
    uint16_t frame_id;         // Số thứ tự frame tăng dần (phát hiện drop frame)
    uint8_t  format;           // 0 = JPEG, 1 = RGB565
    uint8_t  flags;            // Dự phòng (bit 0: frame hợp lệ)
    uint16_t crc16;            // CRC-16/CCITT-FALSE của payload_len bytes ảnh
    uint32_t payload_len;      // Kích thước thực tế của dữ liệu ảnh (bytes)
    uint32_t esp_timestamp_us; // Mốc thời gian esp_timer trên ESP32-P4 (us)
} spi_frame_header_t;

// Đảm bảo kích thước struct khớp tuyệt đối trên cả 2 kiến trúc
_Static_assert(sizeof(spi_frame_header_t) == 16, "spi_frame_header_t must be 16 bytes");

// Hàm tính CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF) dùng chung 2 đầu
static inline uint16_t spi_calc_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFFU;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int b = 0; b < 8; b++) {
            if (crc & 0x8000U) {
                crc = (uint16_t)((crc << 1) ^ 0x1021U);
            } else {
                crc <<= 1;
            }
        }
    }
    return crc;
}

#endif // SPI_CAM_PROTOCOL_H
