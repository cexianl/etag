#include "badge_image.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static size_t load(const char *path, uint8_t *buffer, size_t capacity) {
    FILE *file = fopen(path, "rb");
    assert(file);
    size_t size = fread(buffer, 1, capacity, file);
    assert(fgetc(file) == EOF && !ferror(file));
    fclose(file);
    return size;
}

int main(int argc, char **argv) {
    assert(argc == 3);
    uint8_t tlv[872] = {0};
    uint8_t expected[BADGE_PORTRAIT_TEXT_BYTES + BADGE_AVATAR_BITMAP_BYTES];
    BadgeImage image;
    const uint8_t *message = NULL;
    size_t message_size = 0;
    size_t tlv_size = load(argv[1], tlv, sizeof(tlv));
    size_t expected_size = load(argv[2], expected, sizeof(expected));
    assert(badgeLocateNdef(tlv, tlv_size - 2, &message, &message_size) == BADGE_NDEF_MORE);
    assert(badgeLocateNdef(tlv, tlv_size, &message, &message_size) == BADGE_NDEF_READY);
    assert(badgeDecodeImage(message, message_size, &image) == BADGE_IMAGE_READY);
    if (expected_size == sizeof(expected)) {
        assert(image.has_avatar);
        assert(memcmp(image.text, expected, BADGE_PORTRAIT_TEXT_BYTES) == 0);
        assert(memcmp(image.avatar, expected + BADGE_PORTRAIT_TEXT_BYTES, BADGE_AVATAR_BITMAP_BYTES) == 0);
    } else {
        assert(!image.has_avatar && expected_size == BADGE_IMAGE_BYTES);
        assert(memcmp(image.text, expected, BADGE_IMAGE_BYTES) == 0);
    }
    assert(badgeDecodeImage(message, message_size - 1, &image) == BADGE_IMAGE_INVALID);
    tlv[tlv_size - 2] ^= 1;
    assert(badgeDecodeImage(message, message_size, &image) == BADGE_IMAGE_INVALID);
    puts("Swift badge fixture decoded and validated by firmware.");
    return 0;
}
