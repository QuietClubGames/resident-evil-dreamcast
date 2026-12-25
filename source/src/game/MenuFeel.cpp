// MenuFeel.cpp - how the port's own menus sound and move. Port addition, no
// original address.
//
// The title menu, Game Config and the Extras screens are the port's, so they
// borrow the game's own menu manners rather than inventing new ones:
//
//  - the status screen's three sounds, sound\cursor.wav when the cursor moves
//    or a value steps, decide.wav when something is chosen and cancel.wav when
//    a screen is left, at the volume the game gives them (g_charSfxVolume);
//  - a fade to black and back between screens, drawn with the game's own fade
//    rectangle (g_FadingRect's black variant) at the speed of the original
//    Option Mode's fade, 16 updates. The game's fade (main_loop) suspends
//    task 0 while it runs, which would stop a menu drawing itself; this one is
//    drawn by the menu, over itself, so the menu stays on screen under it;
//  - a slow pulse of the selected entry's brightness.
#include "../Globals.h"
#include "../marni/MarniSound.h"
#include "../platform/platform.h"
#include "../system/AssetPath.h"
#include <cstdio>

#ifdef RE1DC_DIRECT_OPENING_TEST

static const char* const s_menuSoundNames[MENU_SOUND_COUNT] = { "cursor", "decide", "cancel",
                                                                 "ex_start", "ex_pick" };
static int s_menuSoundBanks[MENU_SOUND_COUNT];

// Load the three sounds if they are not in yet. They are small and kept for
// good: nothing that clears the game's own banks (sounds_reset) owns them.
void MenuFeel_LoadSounds(void)
{
    for (int i = 0; i < MENU_SOUND_COUNT; i++) {
        if (s_menuSoundBanks[i] != 0) continue;
        char path[260];
        sprintf(path, GAME_DATA_ROOT "sound\\%s.wav", s_menuSoundNames[i]);
        const int bank = loadSndBankFromWav(path);
        if (bank != 0) {
            pan_set(bank, 0);
            set_volume(bank, g_charSfxVolume);
        }
        s_menuSoundBanks[i] = bank;
    }
}

void MenuFeel_Sound(int which)
{
    if (which < 0 || which >= MENU_SOUND_COUNT) return;
    if (s_menuSoundBanks[which] == 0) MenuFeel_LoadSounds();
    // Extreme Battle's impacts are the owner's files: without one, decide.
    if (s_menuSoundBanks[which] == 0 && which >= MENU_SOUND_EX_START) which = MENU_SOUND_DECIDE;
    if (s_menuSoundBanks[which] != 0) SetSndSlot(s_menuSoundBanks[which], 0);
}

// `level` scaled by a slow pulse, between about 80% and 100% of it, once
// every 1.2 seconds.
int MenuFeel_Pulse(int level)
{
    const unsigned int t = plat_time_ms() % 1200;
    const int rise = (t < 600) ? (int)t : (int)(1200 - t);     // 0..600
    return level * (102 + rise * 26 / 600) / 128;
}

// The fade: 0 = clear, 255 = black.
static int s_fadeLevel = 0;
static int s_fadeStep = 0;
#define MENU_FADE_UPDATES 16

void MenuFeel_FadeOut(void)
{
    s_fadeStep = (256 + MENU_FADE_UPDATES - 1) / MENU_FADE_UPDATES;
}

void MenuFeel_FadeIn(void)
{
    s_fadeLevel = 255;
    s_fadeStep = -(256 + MENU_FADE_UPDATES - 1) / MENU_FADE_UPDATES;
}

// Is the screen black now (a fade out has finished)?
int MenuFeel_IsBlack(void)
{
    return s_fadeLevel >= 255;
}

// Is a fade still under way?
int MenuFeel_Fading(void)
{
    return s_fadeStep != 0;
}

// Draw the fade over what the menu has drawn this update, then move it on.
// Call once an update, last.
void MenuFeel_DrawFade(void)
{
    if (s_fadeLevel > 0) {
        RectDrawDesc rect = g_FadingRect;
        rect.textureId = (unsigned int)(2 | 4) << 28;      // the black fade
        rect.r = rect.g = rect.b = (unsigned char)s_fadeLevel;
        if (s_fadeLevel >= 255) {
            // Full black is the opaque fill (draw_rect's variant 0, its own
            // colour): the blended fade at 255 still let a little through,
            // and a screen held there - PLAYER SELECT reading its files -
            // showed the last menu faintly.
            rect.textureId = 0;
            rect.r = rect.g = rect.b = 0;
        }
        draw_rect(&rect, 0, 0);
    }
    if (s_fadeStep != 0) {
        s_fadeLevel += s_fadeStep;
        if (s_fadeLevel >= 255) { s_fadeLevel = 255; s_fadeStep = 0; }
        if (s_fadeLevel <= 0)   { s_fadeLevel = 0;   s_fadeStep = 0; }
    }
}

// Forget any fade, e.g. when a menu is left for good.
void MenuFeel_ClearFade(void)
{
    s_fadeLevel = 0;
    s_fadeStep = 0;
}

#endif // RE1DC_DIRECT_OPENING_TEST
