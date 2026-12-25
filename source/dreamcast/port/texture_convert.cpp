#include "texture_convert.h"
#include <stdlib.h>
#include <malloc.h>
#include <string.h>

static int next_texture_size(int size) {
    int result = 8;
    while(result < size && result < 1024) result <<= 1;
    return result >= size ? result : 0;
}

// One texel of a 32-bit RGBA image, or of an indexed one (bpp 4 / 8).
static inline uint32_t fetch_rgba(const void *source, int bpp, int width,
                                  int x, int y) {
    if(bpp == 32) {
        const uint8_t *p = (const uint8_t *)source + ((size_t)y * width + x) * 4;
        return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
               ((uint32_t)p[3] << 24);
    }
    const Re1DcIndexedSource *s = (const Re1DcIndexedSource *)source;
    unsigned int index;
    if(bpp == 4) {
        const uint8_t b = s->pixels[(size_t)y * (width / 2) + x / 2];
        index = (x & 1) ? (b >> 4) : (b & 15);
    } else {
        index = s->pixels[(size_t)y * width + x];
    }
    return s->clutRGBA[index];
}

bool re1dc_prepare_texture(int width, int height, int bpp,
                           const void *source, Re1DcTexturePixels *out) {
    return re1dc_prepare_texture_region(width, height, bpp, source, nullptr,
                                        out);
}

bool re1dc_prepare_texture_region(int width, int height, int bpp,
                                  const void *source,
                                  const Re1DcTextureRegion *region,
                                  Re1DcTexturePixels *out) {
    if(!out) return false;
    memset(out, 0, sizeof(*out));
    // 16-bit input is the original room/display image's PS1 RGB555 layout.
    // It avoids a second 32-bit staging image in RAM; the PVR output is
    // exactly the RGB565 result of the old RGB555 -> RGBA -> RGB565 path.
    if(!source || width <= 0 || height <= 0 ||
       (bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32)) return false;
    const bool rgba = bpp == 32 || bpp == 4 || bpp == 8;
    if(!next_texture_size(width) || !next_texture_size(height)) return false;

    const uint8_t *src = (const uint8_t *)source;
    Re1DcTextureFormat format = RE1DC_RGB565;
    // Bounding box of every texel that can contribute to the picture (alpha
    // above zero). Found in the same pass that chooses the format.
    int minX = width, minY = height, maxX = -1, maxY = -1;
    if(rgba) {
        for(int y = 0; y < height; ++y) {
            for(int x = 0; x < width; ++x) {
                const uint8_t alpha = (uint8_t)(fetch_rgba(source, bpp, width, x, y) >> 24);
                if(alpha != 255) {
                    format = alpha == 0 && format != RE1DC_ARGB4444
                        ? RE1DC_ARGB1555 : RE1DC_ARGB4444;
                }
                if(alpha != 0) {
                    if(x < minX) minX = x;
                    if(x > maxX) maxX = x;
                    if(y < minY) minY = y;
                    if(y > maxY) maxY = y;
                }
            }
        }
    }

    // Upload only the part of a sparse image that holds anything. Effect
    // pages, weapon sheets and many item pages are a few sprites on an
    // otherwise transparent 256x256 sheet, and every texture here costs two
    // bytes per texel of an 8 MB pool shared with the framebuffers.
    //
    // The kept rectangle is the bounding box grown by one texel on each side
    // that has source texels beyond it. That ring is transparent by
    // construction, so with clamped addressing a sample anywhere outside the
    // rectangle still resolves to a transparent texel, exactly as it did in
    // the full image - for point and for bilinear sampling alike. The saving
    // is only taken when it reaches a smaller power-of-two allocation.
    int cropX = 0, cropY = 0, cropWidth = width, cropHeight = height;
    const bool regionGiven = region && region->x >= 0 && region->y >= 0 &&
                             region->width > 0 && region->height > 0 &&
                             region->x + region->width <= width &&
                             region->y + region->height <= height;
    if(regionGiven) {
        cropX = region->x; cropY = region->y;
        cropWidth = region->width; cropHeight = region->height;
    } else if(format != RE1DC_RGB565) {
        int x0, y0, x1, y1;
        if(maxX < 0) {                 // nothing visible at all
            x0 = y0 = x1 = y1 = 0;
        } else {
            x0 = minX > 0 ? minX - 1 : 0;
            y0 = minY > 0 ? minY - 1 : 0;
            x1 = maxX < width - 1 ? maxX + 1 : maxX;
            y1 = maxY < height - 1 ? maxY + 1 : maxY;
        }
        const int w = x1 - x0 + 1, h = y1 - y0 + 1;
        if((long)next_texture_size(w) * next_texture_size(h) <
           (long)next_texture_size(width) * next_texture_size(height)) {
            cropX = x0; cropY = y0; cropWidth = w; cropHeight = h;
        }
    }
    const int paddedWidth = next_texture_size(cropWidth);
    const int paddedHeight = next_texture_size(cropHeight);

    const size_t count = (size_t)paddedWidth * paddedHeight;
    // pvr_txr_load_ex needs a 32-byte-aligned source. Allocate the converted
    // pixels that way here so the upload does not need a second full-size copy.
    uint16_t *pixels = (uint16_t *)memalign(32, count * sizeof(uint16_t));
    if(!pixels) return false;
    for(int y = 0; y < paddedHeight; ++y) {
        const int sy = cropY + (y < cropHeight ? y : cropHeight - 1);
        for(int x = 0; x < paddedWidth; ++x) {
            const int sx = cropX + (x < cropWidth ? x : cropWidth - 1);
            uint16_t pixel;
            if(bpp == 16) {
                const uint16_t rgb555 = ((const uint16_t *)src)[(size_t)sy * width + sx];
                const int r5 = rgb555 & 31;
                const int g5 = (rgb555 >> 5) & 31;
                const int b5 = (rgb555 >> 10) & 31;
                const int g6 = ((g5 * 255 / 31) >> 2);
                pixel = (uint16_t)((r5 << 11) | (g6 << 5) | b5);
            } else {
                int r, g, b, a;
                if(rgba) {
                    const uint32_t c = fetch_rgba(source, bpp, width, sx, sy);
                    r = c & 255; g = (c >> 8) & 255; b = (c >> 16) & 255; a = c >> 24;
                } else {
                    const uint8_t *p = src + ((size_t)sy * width + sx) * 3;
                    r = p[2]; g = p[1]; b = p[0]; a = 255;
                }
                if(format == RE1DC_RGB565) {
                    pixel = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) |
                                       (b >> 3));
                } else if(format == RE1DC_ARGB1555) {
                    pixel = (uint16_t)(((a >= 128) << 15) | ((r >> 3) << 10) |
                                       ((g >> 3) << 5) | (b >> 3));
                } else {
                    pixel = (uint16_t)(((a >> 4) << 12) | ((r >> 4) << 8) |
                                       ((g >> 4) << 4) | (b >> 4));
                }
            }
            pixels[(size_t)y * paddedWidth + x] = pixel;
        }
    }
    out->pixels = pixels;
    out->width = width;
    out->height = height;
    out->cropX = cropX;
    out->cropY = cropY;
    out->cropWidth = cropWidth;
    out->cropHeight = cropHeight;
    out->paddedWidth = paddedWidth;
    out->paddedHeight = paddedHeight;
    out->format = format;
    return true;
}
