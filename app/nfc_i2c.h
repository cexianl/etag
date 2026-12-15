#ifndef CC2630_NFC_I2C_H
#define CC2630_NFC_I2C_H

#include <stdbool.h>
#include <stdint.h>

#define NFC_BLOCK_BYTES 16u

#ifndef NFC_I2C_ADDR
#define NFC_I2C_ADDR 0x55u
#endif

typedef enum {
    NFC_OK = 0,
    NFC_CLOCK_TIMEOUT,
    NFC_BUS_BUSY,
    NFC_TIMEOUT,
    NFC_ADDR_NACK,
    NFC_DATA_NACK,
    NFC_ARB_LOST,
    NFC_OTHER_ERROR
} NfcStatus;

const char *nfcStatusName(NfcStatus status);
void nfcPowerOn(void);
NfcStatus nfcI2cInit(void);
void nfcI2cDeinit(void);
/* Call only after the hardware controller has been deinitialized. */
void nfcProbeAddresses(bool include_reserved);
NfcStatus nfcReadBlock(uint8_t block, uint8_t bytes[NFC_BLOCK_BYTES],
                       const char **phase);
#ifdef NFC_LOCK_SETUP
NfcStatus nfcWriteLockSetup(uint8_t block, const uint8_t data[NFC_BLOCK_BYTES]);
/* With I2C already running, false means retry the read during a later poll. */
bool nfcTryUnlock(void);
#endif

#endif
