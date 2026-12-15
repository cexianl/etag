#include "periph.h"
#include <driverlib/aon_batmon.h>
#include <stdio.h>

int main(void) {
    periphInit();
    uartPuts("\r\nCC2630 / UART 115200 / battery & die temperature\r\n");
    AONBatMonEnable();
    for (;;) {
        delay(2000);
        unsigned mv = (AONBatMonBatteryVoltageGet() * 1000u + 128u) >> 8;
        printf("VDD=%u mV  die=%d C\r\n", mv, (int)AONBatMonTemperatureGetDegC());
        fflush(stdout);
    }
}
