#include "ndef.h"

#include <string.h>

static const char *uri_prefixes[] = {
    "", "http://www.", "https://www.", "http://", "https://"
};

const char *ndefUriResultName(NdefUriResult result) {
    switch (result) {
    case NDEF_URI_OK: return "ok";
    case NDEF_URI_NOT_FOUND: return "no URI record";
    case NDEF_URI_EMPTY: return "empty NDEF";
    case NDEF_URI_TRUNCATED: return "truncated or invalid length";
    case NDEF_URI_UNSUPPORTED: return "unsupported URI encoding";
    case NDEF_URI_OUTPUT_SMALL: return "URI output buffer too small";
    }
    return "unknown";
}

static NdefUriResult parse_records(const uint8_t *data, size_t start,
                                   size_t end, char *uri, size_t uri_size) {
    size_t pos = start;
    while (pos < end) {
        if (end - pos < 2) return NDEF_URI_TRUNCATED;
        uint8_t header = data[pos++];
        uint8_t type_length = data[pos++];
        if (header & 0x20) return NDEF_URI_UNSUPPORTED; /* chunked record */

        size_t payload_length;
        if (header & 0x10) { /* short record */
            if (pos == end) return NDEF_URI_TRUNCATED;
            payload_length = data[pos++];
        } else {
            if (end - pos < 4) return NDEF_URI_TRUNCATED;
            payload_length = ((size_t)data[pos] << 24) |
                             ((size_t)data[pos + 1] << 16) |
                             ((size_t)data[pos + 2] << 8) | data[pos + 3];
            pos += 4;
        }

        size_t id_length = 0;
        if (header & 0x08) {
            if (pos == end) return NDEF_URI_TRUNCATED;
            id_length = data[pos++];
        }
        if (type_length > end - pos) return NDEF_URI_TRUNCATED;
        const uint8_t *type = data + pos;
        pos += type_length;
        if (id_length > end - pos) return NDEF_URI_TRUNCATED;
        pos += id_length;
        if (payload_length > end - pos) return NDEF_URI_TRUNCATED;
        const uint8_t *payload = data + pos;
        pos += payload_length;

        if ((header & 0x07) == 0x01 && type_length == 1 && type[0] == 'U') {
            if (payload_length == 0) return NDEF_URI_TRUNCATED;
            uint8_t code = payload[0];
            if (code >= sizeof(uri_prefixes) / sizeof(uri_prefixes[0]))
                return NDEF_URI_UNSUPPORTED;
            const char *prefix = uri_prefixes[code];
            size_t prefix_length = strlen(prefix);
            size_t suffix_length = payload_length - 1;
            if (prefix_length >= uri_size ||
                suffix_length > uri_size - prefix_length - 1)
                return NDEF_URI_OUTPUT_SMALL;
            for (size_t i = 1; i < payload_length; ++i) {
                if (payload[i] < 0x20 || payload[i] > 0x7e)
                    return NDEF_URI_UNSUPPORTED;
            }
            memcpy(uri, prefix, prefix_length);
            memcpy(uri + prefix_length, payload + 1, suffix_length);
            uri[prefix_length + suffix_length] = '\0';
            return NDEF_URI_OK;
        }
    }
    return NDEF_URI_NOT_FOUND;
}

NdefUriResult ndefFindUri(const uint8_t *data, size_t length,
                          char *uri, size_t uri_size) {
    if (!data || !uri || uri_size == 0) return NDEF_URI_OUTPUT_SMALL;
    uri[0] = '\0';
    size_t pos = 0;
    while (pos < length) {
        uint8_t type = data[pos++];
        if (type == 0x00) continue; /* NULL TLV */
        if (type == 0xfe) break;    /* Terminator TLV */
        if (pos == length) return NDEF_URI_TRUNCATED;
        size_t tlv_length = data[pos++];
        if (tlv_length == 0xff) {
            if (length - pos < 2) return NDEF_URI_TRUNCATED;
            tlv_length = ((size_t)data[pos] << 8) | data[pos + 1];
            pos += 2;
        }
        if (tlv_length > length - pos) return NDEF_URI_TRUNCATED;
        if (type == 0x03) {
            if (tlv_length == 0) return NDEF_URI_EMPTY;
            return parse_records(data, pos, pos + tlv_length, uri, uri_size);
        }
        pos += tlv_length;
    }
    return NDEF_URI_NOT_FOUND;
}
