#include "../texture_convert.h"
#include <assert.h>
#include <stdlib.h>

int main() {
    const unsigned char rgb[3 * 3] = {
        0, 0, 255, 0, 255, 0, 255, 0, 0
    }; // BGR: red, green, blue
    Re1DcTexturePixels result;
    assert(re1dc_prepare_texture(3, 1, 24, rgb, &result));
    assert(result.format == RE1DC_RGB565);
    assert(result.paddedWidth == 8 && result.paddedHeight == 8);
    assert(result.pixels[0] == 0xf800);
    assert(result.pixels[1] == 0x07e0);
    assert(result.pixels[2] == 0x001f);
    assert(result.pixels[3] == 0x001f); // padded edge, no black fringe
    free(result.pixels);

    const unsigned char binaryAlpha[8] = {
        0, 255, 0, 0, 0, 255, 0, 255
    };
    assert(re1dc_prepare_texture(2, 1, 32, binaryAlpha, &result));
    assert(result.format == RE1DC_ARGB1555);
    assert(result.pixels[0] == 0x03e0); // transparent green, no black box
    assert(result.pixels[1] == 0x83e0);
    free(result.pixels);

    const unsigned char gradedAlpha[4] = {255, 0, 0, 128};
    assert(re1dc_prepare_texture(1, 1, 32, gradedAlpha, &result));
    assert(result.format == RE1DC_ARGB4444);
    assert(result.pixels[0] == 0x8f00);
    free(result.pixels);

    assert(!re1dc_prepare_texture(1025, 1, 32, gradedAlpha, &result));
    const uint16_t roomPixels[3] = {0x001f, 0x03e0, 0x7c00};
    assert(re1dc_prepare_texture(3, 1, 16, roomPixels, &result));
    assert(result.format == RE1DC_RGB565);
    assert(result.pixels[0] == 0xf800);
    assert(result.pixels[1] == 0x07e0);
    assert(result.pixels[2] == 0x001f);
    assert(result.pixels[3] == 0x001f);
    free(result.pixels);

    // Check the direct RGB555 route against the previous RGBA staging route
    // for every channel level. PS1 bit 15 is ignored by display_image.
    for(int channel = 0; channel < 3; ++channel) {
        for(int level = 0; level < 32; ++level) {
            const uint16_t source = (uint16_t)(0x8000 | (level << (5 * channel)));
            unsigned char rgba[4] = {0, 0, 0, 255};
            rgba[channel] = (unsigned char)(level * 255 / 31);
            Re1DcTexturePixels direct, staged;
            assert(re1dc_prepare_texture(1, 1, 16, &source, &direct));
            assert(re1dc_prepare_texture(1, 1, 32, rgba, &staged));
            assert(direct.pixels[0] == staged.pixels[0]);
            free(direct.pixels);
            free(staged.pixels);
        }
    }

    assert(!re1dc_prepare_texture(1, 1, 8, gradedAlpha, &result));

    // A sparse sheet keeps only its content plus a one-texel transparent
    // ring, so clamped samples outside it stay transparent.
    {
        static unsigned char sheet[32 * 32 * 4];
        const int at = (10 * 32 + 20) * 4; // one opaque red texel at (20, 10)
        sheet[at] = 255;
        sheet[at + 3] = 255;
        assert(re1dc_prepare_texture(32, 32, 32, sheet, &result));
        assert(result.format == RE1DC_ARGB1555);
        assert(result.width == 32 && result.height == 32);
        assert(result.cropX == 19 && result.cropY == 9);
        assert(result.cropWidth == 3 && result.cropHeight == 3);
        assert(result.paddedWidth == 8 && result.paddedHeight == 8);
        assert(result.pixels[1 * 8 + 1] == 0xfc00);   // the texel itself
        assert((result.pixels[0] & 0x8000) == 0);     // ring: transparent
        assert((result.pixels[2 * 8 + 2] & 0x8000) == 0);
        assert((result.pixels[7 * 8 + 7] & 0x8000) == 0); // padding repeats the ring
        free(result.pixels);

        // Content touching every edge cannot be trimmed.
        sheet[3] = 255;
        sheet[(31 * 32 + 31) * 4 + 3] = 255;
        assert(re1dc_prepare_texture(32, 32, 32, sheet, &result));
        assert(result.cropX == 0 && result.cropY == 0);
        assert(result.cropWidth == 32 && result.paddedWidth == 32);
        free(result.pixels);

        // Nothing visible at all: the smallest texture, entirely transparent.
        static unsigned char empty[64 * 64 * 4];
        assert(re1dc_prepare_texture(64, 64, 32, empty, &result));
        assert(result.paddedWidth == 8 && result.paddedHeight == 8);
        for(int i = 0; i < 64; ++i) assert((result.pixels[i] & 0x8000) == 0);
        free(result.pixels);

        // An imposed rectangle keeps exactly those texels, opaque or not.
        static unsigned char halves[16 * 8 * 4];
        for(int i = 0; i < 16 * 8; ++i) {
            halves[i * 4] = (i % 16) < 8 ? 255 : 0;       // left half red
            halves[i * 4 + 2] = (i % 16) < 8 ? 0 : 255;   // right half blue
            halves[i * 4 + 3] = 255;
        }
        const Re1DcTextureRegion right = {8, 0, 8, 8};
        assert(re1dc_prepare_texture_region(16, 8, 32, halves, &right, &result));
        assert(result.format == RE1DC_RGB565);
        assert(result.width == 16 && result.cropX == 8 && result.cropWidth == 8);
        assert(result.paddedWidth == 8 && result.paddedHeight == 8);
        for(int i = 0; i < 64; ++i) assert(result.pixels[i] == 0x001f);
        free(result.pixels);
        const Re1DcTextureRegion outside = {12, 0, 8, 8}; // not inside: ignored
        assert(re1dc_prepare_texture_region(16, 8, 32, halves, &outside, &result));
        assert(result.cropX == 0 && result.cropWidth == 16);
        free(result.pixels);

        // Opaque images are never trimmed, whatever their size.
        static unsigned char solid[20 * 12 * 3];
        assert(re1dc_prepare_texture(20, 12, 24, solid, &result));
        assert(result.cropWidth == 20 && result.cropHeight == 12);
        assert(result.paddedWidth == 32 && result.paddedHeight == 16);
        free(result.pixels);
    }
    return 0;
}
