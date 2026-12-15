#ifndef _EPD_H_
#define _EPD_H_

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

void epdInit(void);
void epdWrite(uint8_t* pData, int iLen);
void epdRefresh(void);
void epdDeinit(void);

uint32_t getImageSize(void);
void drawImageAtAddress(uint32_t addr, uint8_t lut);

void clearScreen(void);
bool epdShowText(const char *text);
bool epdShowRaw1bpp(const uint8_t *data, size_t len);
#ifdef NFC_BADGE
bool epdShowBitmap(const uint8_t *pixels, unsigned width, unsigned height,
                   const uint8_t *avatar, unsigned avatar_side);
#endif
void showSplashScreen(void);
void showAPFound(void);
void showNoAP(void);
void showLongTermSleep(void);

void ledBlink(int pin, int ms);

#endif
