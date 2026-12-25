#ifndef RE1DC_PL_MPEG_API_H
#define RE1DC_PL_MPEG_API_H

#include <stddef.h>
#include <stdint.h>

/* The libmpeg KOS port does not install PL_MPEG's low-level header.  Keep the
   small, ABI-compatible subset used by our queued video player here. */
typedef struct plm_t plm_t;

typedef struct {
    unsigned int width;
    unsigned int height;
    uint8_t *data;
} plm_plane_t;

typedef struct {
    float time;
    unsigned int width;
    unsigned int height;
    plm_plane_t y;
    plm_plane_t cr;
    plm_plane_t cb;
    uint32_t *display;
} plm_frame_t;

plm_t *plm_create_with_filename(const char *filename);
void plm_destroy(plm_t *self);
int plm_get_width(plm_t *self);
int plm_get_height(plm_t *self);
plm_frame_t *plm_decode_video(plm_t *self);

#endif
