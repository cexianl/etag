#include "ndef_text.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void expect(const uint8_t *data, size_t length,
                   NdefTextResult expected_result, const char *expected_text) {
    char text[81];
    NdefTextResult actual = ndefFindText(data, length, text, sizeof(text));
    assert(actual == expected_result);
    if (expected_text) assert(strcmp(text, expected_text) == 0);
}

int main(void) {
    const uint8_t hello[] = {
        0x03, 0x0c, 0xd1, 0x01, 0x08, 'T', 0x02, 'e', 'n',
        'H', 'E', 'L', 'L', 'O', 0xfe
    };
    expect(hello, sizeof(hello), NDEF_TEXT_OK, "HELLO");

    const uint8_t crlf[] = {
        0x03, 0x0b, 0xd1, 0x01, 0x07, 'T', 0x02, 'e', 'n',
        'A', '\r', '\n', 'B', 0xfe
    };
    expect(crlf, sizeof(crlf), NDEF_TEXT_OK, "A\nB");

    const uint8_t empty[] = {0x03, 0x00, 0xfe};
    expect(empty, sizeof(empty), NDEF_TEXT_EMPTY, NULL);
    const uint8_t absent[] = {0x00, 0xfe};
    expect(absent, sizeof(absent), NDEF_TEXT_NOT_FOUND, NULL);
    const uint8_t truncated_tlv[] = {0x03, 0x0c, 0xd1, 0x01};
    expect(truncated_tlv, sizeof(truncated_tlv), NDEF_TEXT_TRUNCATED, NULL);
    const uint8_t truncated_record[] = {
        0x03, 0x05, 0xd1, 0x01, 0x08, 'T', 0x02
    };
    expect(truncated_record, sizeof(truncated_record), NDEF_TEXT_TRUNCATED, NULL);
    const uint8_t utf16[] = {
        0x03, 0x07, 0xd1, 0x01, 0x03, 'T', 0x80, 'A', 'B', 0xfe
    };
    expect(utf16, sizeof(utf16), NDEF_TEXT_UNSUPPORTED, NULL);
    const uint8_t non_ascii[] = {
        0x03, 0x06, 0xd1, 0x01, 0x02, 'T', 0x00, 0xc3, 0xfe
    };
    expect(non_ascii, sizeof(non_ascii), NDEF_TEXT_UNSUPPORTED, NULL);

    char tiny[4];
    assert(ndefFindText(hello, sizeof(hello), tiny, sizeof(tiny)) ==
           NDEF_TEXT_OUTPUT_SMALL);
    puts("NDEF text parser tests passed");
    return 0;
}
