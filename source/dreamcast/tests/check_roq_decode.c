/* Host-side smoke test for the exact DreamRoQ decoder vendored with the game. */
#include "../third_party/libdreamroq/include/dreamroqlib.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned int frames;
static unsigned long long audio_bytes;
static const char *snapshot_path;
static unsigned int snapshot_frame;

static int picture(unsigned short *pixels, int width, int height,
                   int stride, int texture_height) {
    if(!pixels || (width != 256 && width != 320) || height != 240 ||
       stride < width || texture_height != 256)
        return ROQ_INVALID_DIMENSION;
    ++frames;
    if(snapshot_path && frames == snapshot_frame) {
        FILE *out = fopen(snapshot_path, "wb");
        if(!out) return ROQ_CLIENT_PROBLEM;
        fprintf(out, "P6\n%d %d\n255\n", width, height);
        for(int y = 0; y < height; ++y) {
            for(int x = 0; x < width; ++x) {
                unsigned short color = pixels[y * stride + x];
                unsigned char rgb[3] = {
                    (unsigned char)(((color >> 11) & 31) * 255 / 31),
                    (unsigned char)(((color >> 5) & 63) * 255 / 63),
                    (unsigned char)((color & 31) * 255 / 31),
                };
                fwrite(rgb, 1, 3, out);
            }
        }
        fclose(out);
    }
    return ROQ_SUCCESS;
}

static int sound(unsigned char *samples, int bytes, int channels) {
    if(!samples || bytes < 0 || channels != 1)
        return ROQ_CLIENT_PROBLEM;
    audio_bytes += (unsigned int)bytes;
    return ROQ_SUCCESS;
}

static int keep_going(void) { return 0; }

int main(int argc, char **argv) {
    int status;
    unsigned int expected;
    if(argc != 3 && argc != 5) return 2;
    expected = (unsigned int)strtoul(argv[2], NULL, 10);
    if(argc == 5) {
        snapshot_frame = (unsigned int)strtoul(argv[3], NULL, 10);
        snapshot_path = argv[4];
    }
    status = roq_play(argv[1], 0, picture, sound, keep_going);
    printf("%s: status=%d frames=%u expected=%u audio_bytes=%llu\n",
           argv[1], status, frames, expected, audio_bytes);
    return status == ROQ_SUCCESS && frames == expected && audio_bytes != 0 ? 0 : 1;
}
