#pragma once
#include <stddef.h>
#include <stdint.h>

enum Re1DcTextureFormat {
    RE1DC_RGB565,
    RE1DC_ARGB1555,
    RE1DC_ARGB4444
};

struct Re1DcTexturePixels {
    uint16_t *pixels; // linear 16-bit data; caller frees it
    int width, height;           // the source image: what UVs are relative to
    // The rectangle of the source that `pixels` holds, starting at its texel
    // (0, 0). It is the whole image unless a transparent border was trimmed;
    // a sampler maps a source texel (x, y) to (x - cropX, y - cropY) and
    // clamps.
    int cropX, cropY, cropWidth, cropHeight;
    int paddedWidth, paddedHeight;
    Re1DcTextureFormat format;
};

// PC MarniDX uploads 24-bit BGR or 32-bit RGBA. The Dreamcast background path
// also supplies the original 16-bit PS1 RGB555 pixels directly. Convert to a
// PVR-native 16-bit texture, preserving binary or graded transparency.
bool re1dc_prepare_texture(int width, int height, int bpp,
                           const void *source, Re1DcTexturePixels *out);

// As above, but keep exactly the given rectangle of the source instead of
// looking for a transparent border. For images whose users are known to
// sample only that rectangle (one palette's half of a shared model page):
// texels outside it are not uploaded at all, so the caller must be certain.
// A rectangle that does not lie inside the image is ignored.
struct Re1DcTextureRegion {
    int x, y, width, height;
};
bool re1dc_prepare_texture_region(int width, int height, int bpp,
                                  const void *source,
                                  const Re1DcTextureRegion *region,
                                  Re1DcTexturePixels *out);

// bpp 4 or 8: `source` is one of these - an indexed PS1 image (4 bpp: two
// texels a byte, the low nibble first) and its colours as 32-bit RGBA. The
// result is the one the RGBA image built from them would give, without
// building it: a 256x256 sheet otherwise needs a 256 KB block for that image
// on top of the 128 KB of the result, and the heap seldom has one.
struct Re1DcIndexedSource {
    const uint8_t *pixels;
    const uint32_t *clutRGBA;
};
