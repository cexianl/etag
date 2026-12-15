#include "epd.h"
#include "periph.h"

#include <driverlib/uart.h>
#include <inc/hw_memmap.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define IMAGE_BYTES 4736u
#define FRAME_TIMEOUT_MS 3000u

static uint8_t frame_buf[IMAGE_BYTES];

static uint32_t crc32_calc(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            if (crc & 1u) {
                crc = (crc >> 1) ^ 0xEDB88320u;
            } else {
                crc >>= 1;
            }
        }
    }
    return ~crc;
}

static bool uart_read_exact(uint8_t *dst, size_t len, uint32_t timeout_ms) {
    size_t got = 0;
    uint32_t last_rx = millis();
    while (got < len) {
        int32_t ch = UARTCharGetNonBlocking(UART0_BASE);
        if (ch >= 0) {
            dst[got++] = (uint8_t)ch;
            last_rx = millis();
            if ((got & 0xFFu) == 0u) {
                yield();
            }
        } else {
            yield();
            if ((uint32_t)(millis() - last_rx) >= timeout_ms) {
                return false;
            }
        }
    }
    return true;
}

static void wait_for_magic(void) {
    static const uint8_t magic[4] = {'E', 'P', 'D', '1'};
    size_t matched = 0;
    while (matched < sizeof(magic)) {
        int32_t ch = UARTCharGetNonBlocking(UART0_BASE);
        if (ch < 0) {
            yield();
            continue;
        }
        uint8_t b = (uint8_t)ch;
        if (b == magic[matched]) {
            matched++;
        } else if (b == magic[0]) {
            matched = 1;
        } else {
            matched = 0;
        }
    }
}

int main(void) {
    periphInit();
    uartPuts("\r\nREADY 128x296 4736\r\n");

    for (;;) {
        wait_for_magic();

        uint8_t len_bytes[2];
        if (!uart_read_exact(len_bytes, sizeof(len_bytes), FRAME_TIMEOUT_MS)) {
            uartPuts("ERR TIMEOUT\r\n");
            continue;
        }

        uint16_t payload_len = (uint16_t)len_bytes[0] | ((uint16_t)len_bytes[1] << 8);
        if (payload_len != IMAGE_BYTES) {
            printf("ERR LEN %u\r\n", (unsigned)payload_len);
            continue;
        }

        if (!uart_read_exact(frame_buf, IMAGE_BYTES, FRAME_TIMEOUT_MS)) {
            uartPuts("ERR TIMEOUT\r\n");
            continue;
        }

        uint8_t crc_bytes[4];
        if (!uart_read_exact(crc_bytes, sizeof(crc_bytes), FRAME_TIMEOUT_MS)) {
            uartPuts("ERR TIMEOUT\r\n");
            continue;
        }

        uint32_t expected_crc = (uint32_t)crc_bytes[0] |
                                ((uint32_t)crc_bytes[1] << 8) |
                                ((uint32_t)crc_bytes[2] << 16) |
                                ((uint32_t)crc_bytes[3] << 24);
        uint32_t actual_crc = crc32_calc(frame_buf, IMAGE_BYTES);
        if (actual_crc != expected_crc) {
            printf("ERR CRC got=%08lx exp=%08lx\r\n",
                   (unsigned long)actual_crc, (unsigned long)expected_crc);
            continue;
        }

        uartPuts("RX OK, refreshing...\r\n");
        if (epdShowRaw1bpp(frame_buf, IMAGE_BYTES)) {
            uartPuts("OK\r\n");
        } else {
            uartPuts("ERR EPD\r\n");
        }
    }
}
