#include "ndef.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void expect(const uint8_t *data, size_t length,
                   NdefUriResult result, const char *expected) {
    char uri[128];
    NdefUriResult actual = ndefFindUri(data, length, uri, sizeof(uri));
    assert(actual == result);
    if (expected) assert(strcmp(uri, expected) == 0);
}

int main(void) {
    /* NXP AN10992: NDEF URI record for http://www.nxp.com */
    const uint8_t valid[] = {
        0x03, 0x0c, 0xd1, 0x01, 0x08, 'U', 0x01,
        'n', 'x', 'p', '.', 'c', 'o', 'm', 0xfe
    };
    expect(valid, sizeof(valid), NDEF_URI_OK, "http://www.nxp.com");

    const uint8_t with_other_tlvs[] = {
        0x00, 0xfd, 0x01, 0x42,
        0x03, 0x0c, 0xd1, 0x01, 0x08, 'U', 0x01,
        'n', 'x', 'p', '.', 'c', 'o', 'm', 0xfe
    };
    expect(with_other_tlvs, sizeof(with_other_tlvs), NDEF_URI_OK,
           "http://www.nxp.com");

    const uint8_t extended[] = {
        0x03, 0xff, 0x00, 0x0c, 0xd1, 0x01, 0x08, 'U', 0x01,
        'n', 'x', 'p', '.', 'c', 'o', 'm', 0xfe
    };
    expect(extended, sizeof(extended), NDEF_URI_OK, "http://www.nxp.com");

    const uint8_t empty[] = {0x03, 0x00, 0xfe};
    expect(empty, sizeof(empty), NDEF_URI_EMPTY, NULL);
    const uint8_t absent[] = {0x00, 0xfe};
    expect(absent, sizeof(absent), NDEF_URI_NOT_FOUND, NULL);
    const uint8_t short_tlv[] = {0x03, 0x05, 0xd1, 0x01};
    expect(short_tlv, sizeof(short_tlv), NDEF_URI_TRUNCATED, NULL);
    const uint8_t bad_record_length[] = {
        0x03, 0x05, 0xd1, 0x01, 0x08, 'U', 0x01
    };
    expect(bad_record_length, sizeof(bad_record_length), NDEF_URI_TRUNCATED, NULL);
    const uint8_t bad_extended[] = {0x03, 0xff, 0x01};
    expect(bad_extended, sizeof(bad_extended), NDEF_URI_TRUNCATED, NULL);
    const uint8_t text_record[] = {0x03, 0x05, 0xd1, 0x01, 0x01, 'T', 'x'};
    expect(text_record, sizeof(text_record), NDEF_URI_NOT_FOUND, NULL);

    char tiny[8];
    assert(ndefFindUri(valid, sizeof(valid), tiny, sizeof(tiny)) ==
           NDEF_URI_OUTPUT_SMALL);
    puts("NDEF parser tests passed");
    return 0;
}
