#include "periph.h"
#include "nfc_i2c.h"
#include "ndef.h"

#include <stdio.h>

#define NFC_READ_BLOCKS 8u /* block 0 + first 112 bytes of user area */

static void printBlock(uint8_t block, const uint8_t bytes[NFC_BLOCK_BYTES]) {
    printf("block %02X:", block);
    for (unsigned i = 0; i < NFC_BLOCK_BYTES; ++i) printf(" %02X", bytes[i]);
    printf("\r\n");
}

static void idleForever(void) {
    for (;;) yield();
}

int main(void) {
    uint8_t block0[NFC_BLOCK_BYTES];
    uint8_t user[(NFC_READ_BLOCKS - 1) * NFC_BLOCK_BYTES];
    char uri[128];

    periphInit();
    uartPuts("\r\nCC2630 NFC read-only diagnostic / UART 115200\r\n");
    uartPuts("NTAG I2C-family probe at 7-bit address 0x55; one pass only\r\n");
    uartPuts("NFC power init on DIO5\r\n");
    nfcPowerOn();
    delay(100);
    printf("NFC power output DIO5=%d\r\n", digitalRead(NFC_PWR));
    const char *phase;
    NfcStatus status = nfcI2cInit();
    if (status != NFC_OK) {
        printf("I2C init: %s\r\n", nfcStatusName(status));
        if (status != NFC_CLOCK_TIMEOUT) nfcI2cDeinit();
        nfcProbeAddresses(false);
        idleForever();
    }
    status = nfcReadBlock(0, block0, &phase);
    if (status != NFC_OK) {
        printf("block 00 %s: %s\r\n", phase, nfcStatusName(status));
        nfcI2cDeinit();
        delay(750); /* Leave a quiet interval after the hardware I2C attempt. */
        nfcProbeAddresses(false);
        idleForever();
    }
    printBlock(0, block0);
    printf("NTAG UID: %02X:%02X:%02X:%02X:%02X:%02X:%02X\r\n",
           (unsigned)block0[0], (unsigned)block0[1], (unsigned)block0[2],
           (unsigned)block0[3], (unsigned)block0[4], (unsigned)block0[5], (unsigned)block0[6]);
    printf("CC: %02X %02X %02X %02X\r\n",
           block0[12], block0[13], block0[14], block0[15]);

    for (uint8_t block = 1; block < NFC_READ_BLOCKS; ++block) {
        uint8_t *dest = user + (block - 1) * NFC_BLOCK_BYTES;
        status = nfcReadBlock(block, dest, &phase);
        if (status != NFC_OK) {
            printf("block %02X %s: %s\r\n", (unsigned)block, phase, nfcStatusName(status));
            nfcI2cDeinit();
            idleForever();
        }
        printBlock(block, dest);
    }

    nfcI2cDeinit();
    NdefUriResult parsed = ndefFindUri(user, sizeof(user), uri, sizeof(uri));
    if (parsed == NDEF_URI_OK)
        printf("NDEF URI: %s\r\n", uri);
    else
        printf("NDEF URI: %s (raw blocks above)\r\n", ndefUriResultName(parsed));
    uartPuts("Done. No further I2C transactions; reset to repeat.\r\n");
    idleForever();
}
