// Console-specific diagnostics and cleanup for the isolated opening test.
#include "../../src/Globals.h"
#include "../../src/marni/MarniDX.h"
#include "../../src/marni/MarniSystem.h"
#include <stdio.h>

int ShowMessageBox(HWND, LPCSTR message, LPCSTR caption, UINT) {
    fprintf(stderr, "%s: %s\n", caption ? caption : "RESIDENT EVIL",
            message ? message : "");
    return 1;
}

void CleanupVideoConfigAndSaveAllSettings(void) {
    // Test discs are read-only. Release video resources but do not attempt
    // to save PC display settings to /cd.
    MarniDX_DestroyGlobal();
    if(g_pMarniDirect3D) {
        operator_delete(g_pMarniDirect3D);
        g_pMarniDirect3D = nullptr;
    }
}

// rand() and srand() as the Microsoft C runtime the game was built against
// has them. The game calls the C library's generator directly for enemy
// behaviour, and its attract demos are recorded button presses played back
// after srand(0) (game_loop): they were recorded against this sequence, not
// the toolchain's own. (This alone did not stop the third demo's player
// dying - see StartAttractDemo.)
static unsigned int s_randState = 1;

extern "C" void srand(unsigned int seed) {
    s_randState = seed;
}

extern "C" int rand(void) {
    s_randState = s_randState * 214013u + 2531011u;
    return (int)((s_randState >> 16) & 0x7fff);
}
