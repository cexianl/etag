#include "ndef_text.h"

const char *ndefTextResultName(NdefTextResult result) {
    switch (result) {
    case NDEF_TEXT_OK: return "ok";
    case NDEF_TEXT_NOT_FOUND: return "no text record";
    case NDEF_TEXT_EMPTY: return "empty NDEF or text";
    case NDEF_TEXT_TRUNCATED: return "truncated NDEF";
    case NDEF_TEXT_UNSUPPORTED: return "unsupported text encoding";
    case NDEF_TEXT_OUTPUT_SMALL: return "text too long";
    }
    return "unknown";
}

static NdefTextResult parseRecords(const uint8_t *data, size_t pos, size_t end,
                                    char *text, size_t text_size) {
    while (pos < end) {
        if (end - pos < 2) return NDEF_TEXT_TRUNCATED;
        uint8_t header = data[pos++];
        uint8_t type_length = data[pos++];
        if (header & 0x20) return NDEF_TEXT_UNSUPPORTED; /* chunked record */

        size_t payload_length;
        if (header & 0x10) {
            if (pos == end) return NDEF_TEXT_TRUNCATED;
            payload_length = data[pos++];
        } else {
            if (end - pos < 4) return NDEF_TEXT_TRUNCATED;
            payload_length = ((size_t)data[pos] << 24) |
                             ((size_t)data[pos + 1] << 16) |
                             ((size_t)data[pos + 2] << 8) | data[pos + 3];
            pos += 4;
        }

        size_t id_length = 0;
        if (header & 0x08) {
            if (pos == end) return NDEF_TEXT_TRUNCATED;
            id_length = data[pos++];
        }
        if (type_length > end - pos) return NDEF_TEXT_TRUNCATED;
        const uint8_t *type = data + pos;
        pos += type_length;
        if (id_length > end - pos) return NDEF_TEXT_TRUNCATED;
        pos += id_length;
        if (payload_length > end - pos) return NDEF_TEXT_TRUNCATED;
        const uint8_t *payload = data + pos;
        pos += payload_length;

        if ((header & 0x07) != 0x01 || type_length != 1 || type[0] != 'T')
            continue;
        if (payload_length == 0) return NDEF_TEXT_TRUNCATED;
        uint8_t status = payload[0];
        if (status & 0xc0) return NDEF_TEXT_UNSUPPORTED; /* UTF-16 or RFU */
        size_t language_length = status & 0x3f;
        if (language_length > payload_length - 1) return NDEF_TEXT_TRUNCATED;
        const uint8_t *body = payload + 1 + language_length;
        size_t body_length = payload_length - 1 - language_length;
        if (body_length == 0) return NDEF_TEXT_EMPTY;

        size_t out = 0;
        for (size_t i = 0; i < body_length; ++i) {
            uint8_t c = body[i];
            if (c == '\r') {
                if (i + 1 >= body_length || body[i + 1] != '\n')
                    return NDEF_TEXT_UNSUPPORTED;
                ++i;
                c = '\n';
            } else if (c != '\n' && (c < 0x20 || c > 0x7e)) {
                return NDEF_TEXT_UNSUPPORTED; /* built-in EPD font is ASCII */
            }
            if (out + 1 >= text_size) return NDEF_TEXT_OUTPUT_SMALL;
            text[out++] = (char)c;
        }
        text[out] = '\0';
        return NDEF_TEXT_OK;
    }
    return NDEF_TEXT_NOT_FOUND;
}

NdefTextResult ndefFindText(const uint8_t *data, size_t length,
                            char *text, size_t text_size) {
    if (!data || !text || text_size == 0) return NDEF_TEXT_OUTPUT_SMALL;
    text[0] = '\0';
    size_t pos = 0;
    while (pos < length) {
        uint8_t type = data[pos++];
        if (type == 0x00) continue; /* NULL TLV */
        if (type == 0xfe) break;    /* Terminator TLV */
        if (pos == length) return NDEF_TEXT_TRUNCATED;
        size_t tlv_length = data[pos++];
        if (tlv_length == 0xff) {
            if (length - pos < 2) return NDEF_TEXT_TRUNCATED;
            tlv_length = ((size_t)data[pos] << 8) | data[pos + 1];
            pos += 2;
        }
        if (tlv_length > length - pos) return NDEF_TEXT_TRUNCATED;
        if (type == 0x03) {
            if (tlv_length == 0) return NDEF_TEXT_EMPTY;
            return parseRecords(data, pos, pos + tlv_length, text, text_size);
        }
        pos += tlv_length;
    }
    return NDEF_TEXT_NOT_FOUND;
}
