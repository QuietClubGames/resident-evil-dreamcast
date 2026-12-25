// Isolated PVR test: upload PC-layout RGBA, show a cutout, then cleanly exit.
// This is not a game build and contains no copyrighted assets.
#include "../../../src/marni/MarniDX.h"
#include <kos.h>
#include <stdint.h>

// The isolated renderer test does not link the game's room-image owner.
MarniHandle g_displayImageSRV = MARNI_NULL_HANDLE;

int main() {
    MarniDX *graphics = MarniDX_Create();
    int width = 0, height = 0;
    if(!graphics || !graphics->Create(nullptr, 640, 480, TRUE,
                                      &width, &height)) return 1;
    uint8_t image[8 * 8 * 4];
    for(int y = 0; y < 8; ++y) {
        for(int x = 0; x < 8; ++x) {
            uint8_t *p = image + (y * 8 + x) * 4;
            p[0] = 40;
            p[1] = 255;
            p[2] = 50;
            p[3] = (x == 0 || y == 0 || x == 7 || y == 7) ? 0 : 255;
        }
    }
    const MarniHandle cutout = graphics->CreateTexture(8, 8, 32, image,
                                                       nullptr, nullptr);
    if(!cutout) { MarniDX_DestroyGlobal(); return 2; }
    for(int frame = 0; frame < 180; ++frame) {
        graphics->Clear(0.1f, 0.1f, 0.25f, 1.0f);
        graphics->DrawRect(0, 0, width, height, 0xff204070);
        graphics->DrawSprite(160, 80, 320, 320, 0, 0, 1, 1,
                             0xffffffff, cutout);
        graphics->Present();
        thd_sleep(16);
    }
    graphics->DestroyTexture(cutout);
    MarniDX_DestroyGlobal();
    return 0;
}
