#include "nfc_i2c.h"
#include "periph.h"

#include <driverlib/gpio.h>
#include <driverlib/i2c.h>
#include <driverlib/prcm.h>
#include <inc/hw_memmap.h>
#include <inc/hw_sysctl.h>

#define NFC_TIMEOUT_MS 25u

const char *nfcStatusName(NfcStatus status) {
    switch (status) {
    case NFC_OK: return "ok";
    case NFC_CLOCK_TIMEOUT: return "clock enable timeout";
    case NFC_BUS_BUSY: return "bus busy";
    case NFC_TIMEOUT: return "transfer timeout";
    case NFC_ADDR_NACK: return "address NACK";
    case NFC_DATA_NACK: return "data NACK";
    case NFC_ARB_LOST: return "arbitration lost";
    case NFC_OTHER_ERROR: return "other I2C error";
    }
    return "unknown";
}

static NfcStatus runCommand(uint32_t command) {
    I2CMasterIntClear(I2C0_BASE);
    (void)I2CMasterIntStatus(I2C0_BASE, false);
    I2CMasterControl(I2C0_BASE, command);
    /* BUSY alone can still read idle before the command starts. */
    uint32_t start = millis();
    while (!I2CMasterIntStatus(I2C0_BASE, false) || I2CMasterBusy(I2C0_BASE)) {
        if (millis() - start >= NFC_TIMEOUT_MS) return NFC_TIMEOUT;
        yield();
    }
    uint32_t error = I2CMasterErr(I2C0_BASE);
    if (error & I2C_MASTER_ERR_ARB_LOST) return NFC_ARB_LOST;
    if (error & I2C_MASTER_ERR_ADDR_ACK) return NFC_ADDR_NACK;
    if (error & I2C_MASTER_ERR_DATA_ACK) return NFC_DATA_NACK;
    if (error) return NFC_OTHER_ERROR;
    return NFC_OK;
}

static NfcStatus waitForIdleBus(void) {
    uint32_t start = millis();
    while (I2CMasterBusBusy(I2C0_BASE)) {
        if (millis() - start >= NFC_TIMEOUT_MS) return NFC_BUS_BUSY;
        yield();
    }
    return NFC_OK;
}

void nfcPowerOn(void) {
    /* The stock NFC init at 0x425c drives DIO5 high, low, then high,
       with 5 ms before each transition and after I2C setup. Keep the
       tag enabled between polls so the phone can complete its RF write. */
    digitalWrite(NFC_PWR, HIGH);
    /* Stock PIN_Config 0x80c00805: GPIO output high, 8 mA drive,
       normal push-pull, no internal pull, input buffer enabled. */
    IOCPortConfigureSet(NFC_PWR, IOC_PORT_GPIO,
                        IOC_STD_OUTPUT | IOC_CURRENT_8MA | IOC_INPUT_ENABLE);
    GPIO_setOutputEnableDio(NFC_PWR, GPIO_OUTPUT_ENABLE);
    delay(5);
    digitalWrite(NFC_PWR, LOW);
    delay(5);
    digitalWrite(NFC_PWR, HIGH);
    delay(5);
}

NfcStatus nfcI2cInit(void) {
    PRCMPeripheralRunEnable(PRCM_PERIPH_I2C0);
    PRCMLoadSet();
    uint32_t start = millis();
    while (!PRCMLoadGet()) {
        if (millis() - start >= NFC_TIMEOUT_MS) {
            PRCMPeripheralRunDisable(PRCM_PERIPH_I2C0);
            PRCMLoadSet();
            return NFC_CLOCK_TIMEOUT;
        }
        yield();
    }
    IOCPinTypeI2c(I2C0_BASE, NFC_SDA, NFC_SCL);
    I2CMasterInitExpClk(I2C0_BASE, GET_MCU_CLOCK, false); /* 100 kHz */
    return waitForIdleBus();
}

void nfcI2cDeinit(void) {
    I2CMasterDisable(I2C0_BASE);
    PRCMPeripheralRunDisable(PRCM_PERIPH_I2C0);
    PRCMLoadSet();
    uint32_t start = millis();
    while (!PRCMLoadGet() && millis() - start < NFC_TIMEOUT_MS) yield();
    pinMode(NFC_SDA, INPUT);
    pinMode(NFC_SCL, INPUT);
}

NfcStatus nfcReadBlock(uint8_t block, uint8_t bytes[NFC_BLOCK_BYTES],
                       const char **phase) {
    *phase = "bus idle";
    NfcStatus status = waitForIdleBus();
    if (status != NFC_OK) return status;

    /* NTAG I2C-family read: address pointer, STOP, then 16 data bytes.
       The pointer byte is not EEPROM data and does not change tag content. */
    I2CMasterSlaveAddrSet(I2C0_BASE, NFC_I2C_ADDR, false);
    I2CMasterDataPut(I2C0_BASE, block);
    *phase = "block pointer";
    status = runCommand(I2C_MASTER_CMD_SINGLE_SEND);
    if (status != NFC_OK) return status;

    delay(2); /* Allow for the 1 ms RTC tick when meeting the 50 us minimum. */
    I2CMasterSlaveAddrSet(I2C0_BASE, NFC_I2C_ADDR, true);
    for (unsigned i = 0; i < NFC_BLOCK_BYTES; ++i) {
        *phase = i == 0 ? "read start" : "read data";
        uint32_t command = i == 0 ? I2C_MASTER_CMD_BURST_RECEIVE_START :
                           i == NFC_BLOCK_BYTES - 1 ? I2C_MASTER_CMD_BURST_RECEIVE_FINISH :
                           I2C_MASTER_CMD_BURST_RECEIVE_CONT;
        status = runCommand(command);
        if (status != NFC_OK) {
            if (status != NFC_ARB_LOST && status != NFC_TIMEOUT &&
                I2CMasterBusBusy(I2C0_BASE)) {
                I2CMasterControl(I2C0_BASE, I2C_MASTER_CMD_BURST_RECEIVE_ERROR_STOP);
                (void)waitForIdleBus();
            }
            return status;
        }
        bytes[i] = (uint8_t)I2CMasterDataGet(I2C0_BASE);
    }
    return NFC_OK;
}

#ifdef NFC_LOCK_SETUP
NfcStatus nfcWriteLockSetup(uint8_t block, const uint8_t data[NFC_BLOCK_BYTES]) {
    if (block != 0x00 && block != 0x38) return NFC_OTHER_ERROR;
    NfcStatus status = waitForIdleBus();
    if (status != NFC_OK) return status;

    I2CMasterSlaveAddrSet(I2C0_BASE, NFC_I2C_ADDR, false);
    I2CMasterDataPut(I2C0_BASE, block); /* EEPROM block pointer */
    status = runCommand(I2C_MASTER_CMD_BURST_SEND_START);
    for (unsigned i = 0; i < NFC_BLOCK_BYTES && status == NFC_OK; ++i) {
        /* Block 0 returns UID0 when read and takes the slave address on
           write. Echoing UID0 here would move the tag off address 0x55. */
        uint8_t value = block == 0 && i == 0 ? (uint8_t)(NFC_I2C_ADDR << 1) : data[i];
        I2CMasterDataPut(I2C0_BASE, value);
        uint32_t command = i + 1u == NFC_BLOCK_BYTES ?
            I2C_MASTER_CMD_BURST_SEND_FINISH : I2C_MASTER_CMD_BURST_SEND_CONT;
        status = runCommand(command);
    }
    if (status != NFC_OK && status != NFC_ARB_LOST && status != NFC_TIMEOUT &&
        I2CMasterBusBusy(I2C0_BASE)) {
        I2CMasterControl(I2C0_BASE, I2C_MASTER_CMD_BURST_SEND_ERROR_STOP);
        (void)waitForIdleBus();
    }
    return status;
}
#endif
