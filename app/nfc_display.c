#include "periph.h"
#include "nfc_i2c.h"
#include "ndef.h"
#include "ndef_text.h"
#include "epd.h"
#ifdef NFC_BADGE
#include "badge_image.h"
#endif

#include <driverlib/aon_batmon.h>
#include <driverlib/sys_ctrl.h>
#include <driverlib/uart.h>
#include <inc/hw_memmap.h>

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#ifdef NFC_BADGE
/* 872 bytes from the verified Type 2 CC, rounded up to a whole I2C block. */
#define USER_BLOCKS 55u
#define BADGE_TAG_BYTES 872u
#else
#define USER_BLOCKS 7u
#endif
#define USER_BYTES (USER_BLOCKS * NFC_BLOCK_BYTES)
#define DISPLAY_TEXT_BYTES 81u
#define POLL_MS 3000u
#define RF_SETTLE_MS 750u
#define RF_TEST_MS 45000u

/* Called with the I2C peripheral off and the tag still powered. */
static void waitForNextPoll(void) {
    uint32_t start = millis();
    while (millis() - start < POLL_MS) {
        if (UARTCharGetNonBlocking(UART0_BASE) == 'p') {
            delay(RF_SETTLE_MS);
            uartPuts("I2C paused for 45 s. Write with the phone now.\r\n");
            delay(RF_TEST_MS);
            uartPuts("I2C polling resumed.\r\n");
            return;
        }
        delay(10);
    }
}

static bool logTagInfo(void) {
    uint8_t block[NFC_BLOCK_BYTES];
    const char *phase;
    NfcStatus status = nfcReadBlock(0, block, &phase);
    if (status != NFC_OK) {
        printf("NFC tag info %s: %s\r\n", phase, nfcStatusName(status));
        return false;
    }

    /* The NTAG UID occupies the first seven consecutive bytes. */
    printf("NTAG UID at 0x%02X: %02X:%02X:%02X:%02X:%02X:%02X:%02X\r\n",
           (unsigned)NFC_I2C_ADDR, (unsigned)block[0], (unsigned)block[1],
           (unsigned)block[2], (unsigned)block[3], (unsigned)block[4],
           (unsigned)block[5], (unsigned)block[6]);
    /* NFC Forum Type 2 block 0, as mapped on NTAG I2C. */
    printf("NFC static lock: %02X %02X; CC: %02X %02X %02X %02X\r\n",
           (unsigned)block[10], (unsigned)block[11], (unsigned)block[12],
           (unsigned)block[13], (unsigned)block[14], (unsigned)block[15]);
#if NFC_I2C_ADDR == 0
    /* An ACK at the reserved address alone does not identify the device. */
    if (block[0] != 0x04 || block[12] != 0xe1 || (block[13] & 0xf0) != 0x10) {
        uartPuts("Block 00 does not look like the expected NFC Forum Type 2 tag.\r\n");
        return false;
    }
#endif
    return true;
}

static NfcStatus readUser(uint8_t data[USER_BYTES], size_t *data_size) {
    *data_size = 0;
    for (uint8_t block = 1; block <= USER_BLOCKS; ++block) {
        const char *phase;
        NfcStatus status = nfcReadBlock(block,
                                       data + (block - 1u) * NFC_BLOCK_BYTES,
                                       &phase);
        if (status != NFC_OK) {
            printf("NFC block %02X %s: %s (PWR=%d SDA=%d SCL=%d)\r\n",
                   (unsigned)block, phase, nfcStatusName(status),
                   digitalRead(NFC_PWR), digitalRead(NFC_SDA), digitalRead(NFC_SCL));
            return status;
        }
        *data_size += NFC_BLOCK_BYTES;
#ifdef NFC_BADGE
        if (*data_size > BADGE_TAG_BYTES) *data_size = BADGE_TAG_BYTES;
        const uint8_t *message = NULL;
        size_t message_size = 0;
        if (badgeLocateNdef(data, *data_size, &message, &message_size) != BADGE_NDEF_MORE)
            break;
#endif
    }
    return NFC_OK;
}

static bool decodeDisplayText(const uint8_t *data, size_t data_size,
                              char text[DISPLAY_TEXT_BYTES]) {
    NdefTextResult result = ndefFindText(data, data_size,
                                         text, DISPLAY_TEXT_BYTES);
    if (result == NDEF_TEXT_OK) return true;
    if (result != NDEF_TEXT_NOT_FOUND) {
        printf("NDEF text: %s\r\n", ndefTextResultName(result));
        return false;
    }

    NdefUriResult uri = ndefFindUri(data, data_size, text, DISPLAY_TEXT_BYTES);
    if (uri == NDEF_URI_OK) return true;
    printf("NDEF URI: %s\r\n", ndefUriResultName(uri));
    return false;
}

int main(void) {
    static uint8_t first[USER_BYTES];
    static uint8_t second[USER_BYTES];
    size_t first_size = 0, second_size = 0;
#ifdef NFC_BADGE
    static BadgeImage image;
    static uint8_t last_badge[BADGE_TAG_BYTES];
    size_t last_badge_size = 0;
#endif
    char text[DISPLAY_TEXT_BYTES];
    char last_shown[DISPLAY_TEXT_BYTES] = {0};
    bool have_shown = false;
    bool tag_info_reported = false;
#ifdef NFC_LOCK_SETUP
    bool unlock_pending = true;
    bool have_probed_addresses = false;
#endif

    periphInit();
    uartPuts("\r\nCC2630 NFC display / UART 115200\r\n");
    uint32_t reset = SysCtrlResetSourceGet();
    printf("NFC power init on DIO5; reset source=%lu%s\r\n", (unsigned long)reset,
           reset == RSTSRC_VDDS_LOSS ? " (VDDS brownout)" : "");
    AONBatMonEnable();
    printf("I2C address 0x%02X; NFC polling 3 s\r\n", (unsigned)NFC_I2C_ADDR);
#ifdef NFC_BADGE
    uartPuts("Badge bitmap v1/v2; 128x128 avatar; NDEF Text and URI also supported.\r\n");
#endif
    uartPuts("Send p over UART to pause I2C for a phone write test.\r\n");
    nfcPowerOn();
    delay(100);
    if (AONBatMonNewBatteryMeasureReady()) {
        unsigned mv = (AONBatMonBatteryVoltageGet() * 1000u + 128u) >> 8;
        printf("MCU supply at startup: %u mV\r\n", mv);
    }
#ifdef NFC_LOCK_SETUP
    uartPuts("NFC unlock waiting for a stable I2C read.\r\n");
#endif

    for (;;) {
        NfcStatus status = nfcI2cInit();
        if (status != NFC_OK) {
            printf("I2C init: %s (PWR=%d SDA=%d SCL=%d)\r\n", nfcStatusName(status),
                   digitalRead(NFC_PWR), digitalRead(NFC_SDA), digitalRead(NFC_SCL));
            if (status != NFC_CLOCK_TIMEOUT) nfcI2cDeinit();
            waitForNextPoll();
            continue;
        }

#if NFC_I2C_ADDR == 0
        if (!tag_info_reported) {
            tag_info_reported = logTagInfo();
            if (!tag_info_reported) {
                nfcI2cDeinit();
                waitForNextPoll();
                continue;
            }
        }
#endif
        status = readUser(first, &first_size);
        if (status == NFC_OK) {
            delay(50);
            status = readUser(second, &second_size);
        }
        bool stable = status == NFC_OK && first_size == second_size &&
                      memcmp(first, second, first_size) == 0;
#ifdef NFC_LOCK_SETUP
        if (stable && unlock_pending) {
            unlock_pending = !nfcTryUnlock();
        }
#endif
        if (stable && !tag_info_reported) {
            tag_info_reported = logTagInfo();
        }
        nfcI2cDeinit(); /* release the tag before any screen refresh */

        if (status != NFC_OK) {
#ifdef NFC_LOCK_SETUP
            if (status == NFC_ADDR_NACK && !have_probed_addresses) {
                have_probed_addresses = true;
                delay(750);
                nfcProbeAddresses(false);
            }
#endif
            waitForNextPoll();
            continue;
        }
        if (!stable) {
            uartPuts("NFC changed during read; retrying\r\n");
            waitForNextPoll();
            continue;
        }
#ifdef NFC_BADGE
        const uint8_t *message = NULL;
        size_t message_size = 0;
        if (badgeLocateNdef(first, first_size, &message, &message_size) == BADGE_NDEF_READY) {
            if (message_size == last_badge_size && memcmp(message, last_badge, message_size) == 0) {
                waitForNextPoll();
                continue;
            }
            BadgeImageState badge = badgeDecodeImage(message, message_size, &image);
            if (badge != BADGE_IMAGE_OTHER) {
                if (badge == BADGE_IMAGE_INVALID) {
                    uartPuts("Badge data rejected: invalid format or checksum.\r\n");
                } else {
                    unsigned width = image.has_avatar ? BADGE_PORTRAIT_TEXT_WIDTH : BADGE_WIDTH;
                    unsigned height = image.has_avatar ? BADGE_PORTRAIT_TEXT_HEIGHT : BADGE_HEIGHT;
                    if (epdShowBitmap(image.text, width, height, image.has_avatar ? image.avatar : NULL,
                                      image.has_avatar ? BADGE_AVATAR_SIDE : 0u)) {
                        memcpy(last_badge, message, message_size);
                        last_badge_size = message_size;
                        have_shown = false;
                        uartPuts(image.has_avatar ? "Badge with avatar displayed.\r\n" :
                                                   "Badge display updated.\r\n");
                    } else {
                        uartPuts("Badge display update failed; will retry.\r\n");
                    }
                }
                waitForNextPoll();
                continue;
            }
        }
#endif
        if (!decodeDisplayText(first, first_size, text)) {
            waitForNextPoll();
            continue;
        }
        if (!have_shown || strcmp(text, last_shown) != 0) {
            printf("Display update: %s\r\n", text);
            if (epdShowText(text)) {
                strcpy(last_shown, text); /* parser bounds this string */
                have_shown = true;
#ifdef NFC_BADGE
                last_badge_size = 0;
#endif
                uartPuts("Display refresh complete\r\n");
            } else {
                uartPuts("Display update failed; will retry\r\n");
            }
        }
        waitForNextPoll();
    }
}
