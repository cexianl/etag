#ifndef CC2630_BADGE_IMAGE_H
#define CC2630_BADGE_IMAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BADGE_WIDTH 144u
#define BADGE_HEIGHT 44u
#define BADGE_IMAGE_BYTES (BADGE_WIDTH / 8u * BADGE_HEIGHT)
#define BADGE_PORTRAIT_TEXT_WIDTH 80u
#define BADGE_PORTRAIT_TEXT_HEIGHT 30u
#define BADGE_PORTRAIT_TEXT_BYTES (BADGE_PORTRAIT_TEXT_WIDTH / 8u * BADGE_PORTRAIT_TEXT_HEIGHT)
#define BADGE_AVATAR_SIDE 128u
#define BADGE_AVATAR_TILE_SIDE 4u
#define BADGE_AVATAR_TILES_PER_ROW (BADGE_AVATAR_SIDE / BADGE_AVATAR_TILE_SIDE)
#define BADGE_AVATAR_TILE_BYTES (BADGE_AVATAR_TILES_PER_ROW * BADGE_AVATAR_TILES_PER_ROW / 2u)
#define BADGE_AVATAR_BITMAP_BYTES (BADGE_AVATAR_SIDE / 8u * BADGE_AVATAR_SIDE)

typedef struct {
    bool has_avatar;
    uint8_t text[BADGE_IMAGE_BYTES];
    uint8_t avatar[BADGE_AVATAR_BITMAP_BYTES];
} BadgeImage;

typedef enum {
    BADGE_NDEF_MORE,
    BADGE_NDEF_NONE,
    BADGE_NDEF_READY
} BadgeNdefState;

typedef enum {
    BADGE_IMAGE_OTHER,
    BADGE_IMAGE_INVALID,
    BADGE_IMAGE_READY
} BadgeImageState;

BadgeNdefState badgeLocateNdef(const uint8_t *data, size_t size,
                              const uint8_t **message, size_t *message_size);
BadgeImageState badgeDecodeImage(const uint8_t *message, size_t size,
                                 BadgeImage *image);

#endif
