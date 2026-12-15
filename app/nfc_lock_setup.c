#include "nfc_i2c.h"
#include "periph.h"

#include <stdio.h>
#include <string.h>

#define STATIC_BLOCK 0x00u
#define DYNAMIC_BLOCK_1K 0x38u
#define STATIC_LOCK 10u
#define DYNAMIC_LOCK 8u

static void printBlock(const char *label, uint8_t number,
                       const uint8_t data[NFC_BLOCK_BYTES]) {
    printf("%s block %02X:", label, (unsigned)number);
    for (unsigned i = 0; i < NFC_BLOCK_BYTES; ++i) printf(" %02X", (unsigned)data[i]);
    uartPuts("\r\n");
}

static bool readBlock(uint8_t number, uint8_t data[NFC_BLOCK_BYTES]) {
    const char *phase;
    NfcStatus status = nfcReadBlock(number, data, &phase);
    if (status == NFC_OK) return true;
    printf("NFC unlock block %02X %s: %s\r\n", (unsigned)number, phase, nfcStatusName(status));
    return false;
}

static bool has1kLayout(const uint8_t data[NFC_BLOCK_BYTES]) {
    /* This CC is used by the NTAG I2C 1K layout. UID0 is the NXP ID. */
    static const uint8_t cc[] = {0xe1, 0x10, 0x6d, 0x00};
    if (data[0] == 0x04 && memcmp(data + 12, cc, sizeof(cc)) == 0) return true;
    uartPuts("NFC unlock skipped: block 00 does not match the NTAG I2C 1K layout.\r\n");
    return false;
}

static bool clearLocks(uint8_t number, const uint8_t before[NFC_BLOCK_BYTES],
                       size_t offset, size_t count) {
    uint8_t expected[NFC_BLOCK_BYTES];
    uint8_t readback[NFC_BLOCK_BYTES];
    memcpy(expected, before, sizeof(expected));
    memset(expected + offset, 0, count);
    if (memcmp(expected, before, sizeof(expected)) == 0) return true;

    NfcStatus status = nfcWriteLockSetup(number, expected);
    delay(12); /* Wait for EEPROM programming, including after an ambiguous error. */
    bool readOk = readBlock(number, readback);
    if (readOk) printBlock("Readback", number, readback);
    if (readOk && memcmp(readback, expected, sizeof(expected)) == 0) return true;

    printf("NFC unlock block %02X not verified; write status: %s\r\n",
           (unsigned)number, nfcStatusName(status));
    return false;
}

bool nfcTryUnlock(void) {
    uint8_t staticBytes[NFC_BLOCK_BYTES];
    uint8_t dynamicBytes[NFC_BLOCK_BYTES];

    if (!readBlock(STATIC_BLOCK, staticBytes)) return false;
    if (!has1kLayout(staticBytes)) {
        printBlock("Before", STATIC_BLOCK, staticBytes);
        return true;
    }
    if (!readBlock(DYNAMIC_BLOCK_1K, dynamicBytes)) return false;

    printBlock("Before", STATIC_BLOCK, staticBytes);
    printBlock("Before", DYNAMIC_BLOCK_1K, dynamicBytes);
    if (dynamicBytes[11] != 0x00) {
        uartPuts("NFC unlock skipped: unexpected NTAG I2C 1K lock layout.\r\n");
        return true;
    }

    /* If interrupted, the next reset can continue without rewriting cleared locks. */
    if (clearLocks(DYNAMIC_BLOCK_1K, dynamicBytes, DYNAMIC_LOCK, 3) &&
        clearLocks(STATIC_BLOCK, staticBytes, STATIC_LOCK, 2)) {
        uartPuts("NFC locks verified: static 00 00; dynamic 00 00 00.\r\n");
    } else {
        uartPuts("NFC unlock stopped after an unverified write. Check power and reset to retry.\r\n");
    }
    return true;
}
