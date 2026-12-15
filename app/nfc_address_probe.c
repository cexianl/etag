#include "periph.h"

#include <driverlib/cpu.h>
#include <driverlib/gpio.h>
#include <inc/hw_sysctl.h>
#include <stdio.h>

typedef enum {
    ADDRESS_ACK,
    ADDRESS_NACK,
    BUS_NOT_IDLE,
} AddressResult;

static void halfPeriod(void) {
    CPUdelay(GET_MCU_CLOCK / 450000u);
}

static bool releaseClock(void) {
    digitalWrite(NFC_SCL, HIGH);
    uint32_t start = millis();
    while (digitalRead(NFC_SCL) == LOW) {
        if (millis() - start >= 2u) return false;
        yield();
    }
    return true;
}

static void openDrain(uint32_t pin) {
    digitalWrite(pin, HIGH);
    IOCPortConfigureSet(pin, IOC_PORT_GPIO,
                        (IOC_STD_INPUT & ~IOC_IOPULL_M) |
                        IOC_IOPULL_UP | IOC_IOMODE_OPEN_DRAIN_NORMAL);
    GPIO_setOutputEnableDio(pin, GPIO_OUTPUT_ENABLE);
}

/* START, address with R/W=0, ACK bit, STOP. No pointer or data bytes. */
static AddressResult probeAddress(uint8_t address) {
    if (!releaseClock() || digitalRead(NFC_SDA) == LOW) return BUS_NOT_IDLE;
    halfPeriod();
    digitalWrite(NFC_SDA, LOW);
    halfPeriod();
    digitalWrite(NFC_SCL, LOW);

    uint8_t wireAddress = (uint8_t)(address << 1);
    for (uint8_t mask = 0x80u; mask != 0u; mask >>= 1) {
        bool high = (wireAddress & mask) != 0u;
        digitalWrite(NFC_SDA, high ? HIGH : LOW);
        halfPeriod();
        if (!releaseClock()) return BUS_NOT_IDLE;
        halfPeriod();
        if (high && digitalRead(NFC_SDA) == LOW) return BUS_NOT_IDLE;
        digitalWrite(NFC_SCL, LOW);
    }

    digitalWrite(NFC_SDA, HIGH);
    halfPeriod();
    if (!releaseClock()) return BUS_NOT_IDLE;
    halfPeriod();
    bool ack = digitalRead(NFC_SDA) == LOW;
    digitalWrite(NFC_SCL, LOW);

    digitalWrite(NFC_SDA, LOW);
    halfPeriod();
    if (!releaseClock()) return BUS_NOT_IDLE;
    halfPeriod();
    digitalWrite(NFC_SDA, HIGH);
    halfPeriod();
    return digitalRead(NFC_SDA) == LOW ? BUS_NOT_IDLE : (ack ? ADDRESS_ACK : ADDRESS_NACK);
}

void nfcProbeAddresses(bool include_reserved) {
    uartPuts(include_reserved ?
             "GPIO I2C address probe (no data): 0x00-0x7F\r\n" :
             "GPIO I2C address probe (no data): 0x02, 0x08-0x77\r\n");
    openDrain(NFC_SDA);
    openDrain(NFC_SCL);

    unsigned found = 0;
    for (unsigned address = 0; address < 0x80u; ++address) {
        /* Normal diagnostic mode skips reserved addresses, except the
           alternative NTAG address documented by NXP (0x02). */
        if (!include_reserved && address != 0x02u &&
            (address < 0x08u || address > 0x77u)) continue;

        AddressResult result = probeAddress((uint8_t)address);
        if (result == BUS_NOT_IDLE) {
            printf("GPIO I2C probe interrupted at 0x%02X: SDA=%d SCL=%d\r\n",
                   (unsigned)address, digitalRead(NFC_SDA), digitalRead(NFC_SCL));
            goto done;
        }
        if (result == ADDRESS_ACK) {
            printf("GPIO I2C ACK: 0x%02X (wire byte 0x%02X)\r\n", address, address << 1);
            ++found;
        }
        yield();
    }
    printf("GPIO I2C probe complete: %u address(es) responded\r\n", found);

done:
    pinMode(NFC_SDA, INPUT);
    pinMode(NFC_SCL, INPUT);
}
