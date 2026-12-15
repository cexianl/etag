#include "nfc_i2c.h"
#include "periph.h"

#include <stdio.h>

int main(void) {
    periphInit();
    uartPuts("\r\nCC2630 NFC full I2C address scan / UART 115200\r\n");
    nfcPowerOn();
    delay(150);
    printf("DIO5 power output=%d\r\n", digitalRead(NFC_PWR));
    nfcProbeAddresses(true);
    for (;;) yield();
}
