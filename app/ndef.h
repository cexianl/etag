#ifndef CC2630_NDEF_H
#define CC2630_NDEF_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    NDEF_URI_OK = 0,
    NDEF_URI_NOT_FOUND,
    NDEF_URI_EMPTY,
    NDEF_URI_TRUNCATED,
    NDEF_URI_UNSUPPORTED,
    NDEF_URI_OUTPUT_SMALL
} NdefUriResult;

NdefUriResult ndefFindUri(const uint8_t *data, size_t length,
                          char *uri, size_t uri_size);
const char *ndefUriResultName(NdefUriResult result);

#endif
