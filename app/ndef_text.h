#ifndef CC2630_NDEF_TEXT_H
#define CC2630_NDEF_TEXT_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    NDEF_TEXT_OK = 0,
    NDEF_TEXT_NOT_FOUND,
    NDEF_TEXT_EMPTY,
    NDEF_TEXT_TRUNCATED,
    NDEF_TEXT_UNSUPPORTED,
    NDEF_TEXT_OUTPUT_SMALL
} NdefTextResult;

NdefTextResult ndefFindText(const uint8_t *data, size_t length,
                            char *text, size_t text_size);
const char *ndefTextResultName(NdefTextResult result);

#endif
