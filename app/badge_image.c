#include "badge_image.h"

#include <stdbool.h>
#include <string.h>

static const char badge_mime[] = "application/vnd.cc2630.badge";
/* 4×4 black-and-white tiles in the same order as iOS AvatarArtwork. */
static const uint16_t avatar_masks[16] = {
    0x0000, 0x8020, 0xa0a0, 0xa5a5, 0xafaf, 0xfdf7, 0xffff, 0x3333,
    0xcccc, 0x00ff, 0xff00, 0x137f, 0x8cef, 0xfec8, 0xf731, 0xaaff
};

BadgeNdefState badgeLocateNdef(const uint8_t *data, size_t size,
                              const uint8_t **message, size_t *message_size) {
    size_t pos = 0;
    while (pos < size) {
        uint8_t type = data[pos++];
        if (type == 0x00) continue;
        if (type == 0xfe) return BADGE_NDEF_NONE;
        if (pos == size) return BADGE_NDEF_MORE;

        size_t length = data[pos++];
        if (length == 0xff) {
            if (size - pos < 2) return BADGE_NDEF_MORE;
            length = ((size_t)data[pos] << 8) | data[pos + 1];
            pos += 2;
        }
        if (length > size - pos) return BADGE_NDEF_MORE;
        if (type == 0x03) {
            if (length == 0) return BADGE_NDEF_NONE;
            *message = data + pos;
            *message_size = length;
            return BADGE_NDEF_READY;
        }
        pos += length;
    }
    return BADGE_NDEF_MORE;
}

static bool decodeRuns(const uint8_t *data, size_t size,
                       uint8_t pixels[BADGE_IMAGE_BYTES]) {
    size_t pos = 0;
    size_t out = 0;
    while (pos < size) {
        uint8_t token = data[pos++];
        bool repeated = token >= 0x80;
        size_t count = repeated ? (token & 0x7f) + 3u : token + 1u;
        if (count > BADGE_IMAGE_BYTES - out) return false;
        if (repeated) {
            if (pos == size) return false;
            memset(pixels + out, data[pos++], count);
        } else {
            if (count > size - pos) return false;
            memcpy(pixels + out, data + pos, count);
            pos += count;
        }
        out += count;
    }
    return out == BADGE_IMAGE_BYTES;
}

static uint16_t imageCrc(const uint8_t *pixels, size_t size) {
    uint16_t crc = 0xffff;
    for (size_t i = 0; i < size; ++i) {
        crc ^= (uint16_t)(pixels[i] << 8);
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (uint16_t)((crc << 1) ^ ((crc & 0x8000u) ? 0x1021u : 0u));
    }
    return crc;
}

static void decodeAvatar(const uint8_t *tiles, uint8_t *pixels) {
    for (size_t i = 0; i < BADGE_AVATAR_TILE_BYTES; ++i) {
        size_t first_tile = i * 2u;
        size_t row = first_tile / BADGE_AVATAR_TILES_PER_ROW * BADGE_AVATAR_TILE_SIDE;
        size_t column = first_tile % BADGE_AVATAR_TILES_PER_ROW * BADGE_AVATAR_TILE_SIDE / 8u;
        uint16_t left = avatar_masks[tiles[i] >> 4];
        uint16_t right = avatar_masks[tiles[i] & 0x0fu];
        for (unsigned y = 0; y < BADGE_AVATAR_TILE_SIDE; ++y) {
            unsigned shift = 12u - 4u * y;
            pixels[(row + y) * (BADGE_AVATAR_SIDE / 8u) + column] =
                (uint8_t)(((left >> shift) & 0x0fu) << 4) | (uint8_t)((right >> shift) & 0x0fu);
        }
    }
}

BadgeImageState badgeDecodeImage(const uint8_t *message, size_t size,
                                 BadgeImage *image) {
    /* The iOS app sends a single MIME record, with no identifier or chunks. */
    if (size < 3 || (message[0] & 0x07u) != 0x02u)
        return BADGE_IMAGE_OTHER;
    bool short_record = (message[0] & 0x10u) != 0;
    size_t offset = short_record ? 3u : 6u;
    size_t type_size = sizeof(badge_mime) - 1;
    if (message[1] != type_size || size < offset + type_size ||
        memcmp(message + offset, badge_mime, type_size) != 0)
        return BADGE_IMAGE_OTHER;
    if (message[0] != (short_record ? 0xd2u : 0xc2u))
        return BADGE_IMAGE_INVALID;

    uint32_t payload_size = message[2];
    if (!short_record) {
        for (size_t i = 3; i < 6; ++i) payload_size = (payload_size << 8) | message[i];
    }
    offset += type_size;
    if (payload_size != size - offset || payload_size < 4)
        return BADGE_IMAGE_INVALID;
    const uint8_t *payload = message + offset;
    const uint8_t *body = payload + 4;
    size_t body_size = payload_size - 4u;
    uint16_t expected = ((uint16_t)payload[2] << 8) | payload[3];

    if (payload[0] == 2) {
        if (payload[1] != 0 || body_size != BADGE_PORTRAIT_TEXT_BYTES + BADGE_AVATAR_TILE_BYTES ||
            imageCrc(body, body_size) != expected)
            return BADGE_IMAGE_INVALID;
        memcpy(image->text, body, BADGE_PORTRAIT_TEXT_BYTES);
        decodeAvatar(body + BADGE_PORTRAIT_TEXT_BYTES, image->avatar);
        image->has_avatar = true;
        return BADGE_IMAGE_READY;
    }
    if (payload[0] != 1) return BADGE_IMAGE_INVALID;
    if (payload[1] == 0 && body_size == BADGE_IMAGE_BYTES) {
        memcpy(image->text, body, BADGE_IMAGE_BYTES);
    } else if (payload[1] != 1 || !decodeRuns(body, body_size, image->text)) {
        return BADGE_IMAGE_INVALID;
    }
    image->has_avatar = false;
    return imageCrc(image->text, BADGE_IMAGE_BYTES) == expected ? BADGE_IMAGE_READY : BADGE_IMAGE_INVALID;
}
