// vmu_screen_kos.cpp - pictures on the VMU's screen, as Resident Evil 3's
// Dreamcast release shows them on its own.
//
// Every VMU plugged into a controller gets the same picture:
//
//  - the title, on the title, menus, films, scenes, doors, death and ending;
//  - at character select, the portrait of the character highlighted; in
//    Extras -> Costumes, of the character whose outfits are on screen;
//  - in play (the status screen included), the heartbeat: FINE, CAUTION or
//    DANGER by RE1's own rule - the status screen's, health less one over a
//    quarter of full health (MainMenu.cpp, DAT_00ae9f2f): 2-3 FINE, 1
//    CAUTION, 0 DANGER - and the POISON set of the three while poisoned
//    (healthStatusFlags & 0x22). It steps through its four frames at
//    RE3's speed: one every 11 of its 30-a-second updates (RE3 1ST_READ.BIN
//    0x8c02b640), about 0.37 s, a change of state showing the new set at
//    the frame it has reached;
//  - when the player changes character in play (Chris and Rebecca), the
//    new one's portrait for 4 seconds;
//  - ACCESS while a file is written to a memory card, then Ok (1 s) or
//    Error (2 s).
//
// The pictures are the owner's (dreamcast/tools/make_vmu_screen.py makes
// Data/VMUSCR.BIN from the `VMU Art` folder); without that file the VMU
// screens are left alone. A picture is sent only when it changes, and
// vmu_draw_lcd only queues it, so this costs the game nothing per update.
#include "../../src/Globals.h"
#include "../../src/platform/platform.h"
#include "../../src/system/AssetPath.h"
#include <kos.h>
#include <dc/maple.h>
#include <dc/maple/vmu.h>
#include <new>
#include <stdio.h>
#include <string.h>

unsigned int g_Re1DcPlayFrames = 0;     // GameLoop.cpp, MainMenu.cpp
const char* volatile g_Re1DcDoing = "STARTING UP";      // Globals.h, the crash screen
const char* volatile g_Re1DcDoingWhich = "";
char g_Re1DcLastFile[48] = "";

namespace {

enum {
    PIC_TITLE = 0,
    PIC_PORTRAIT = 1,       // + Re1DcVmuPortrait's character: Chris, Jill, Rebecca, Barry
    PIC_ACCESS = 5,
    PIC_OK = 6,
    PIC_ERROR = 7,
    PIC_HEART = 9,          // + 4 * (0 FINE, 1 CAUTION, 2 DANGER) + frame
    PIC_POISON = 21,        // the same, poisoned
    PIC_COUNT = 33,
};
const int kPictureBytes = 48 * 32 / 8;
const int kDevices = MAPLE_PORT_COUNT * MAPLE_UNIT_COUNT;

uint8_t *s_pictures = nullptr;
bool s_tried = false;
int s_drawn[kDevices];              // picture each VMU shows, -1 none yet

int s_portrait = -1;                // asked for by the screen showing a character
uint64_t s_portraitUntil = 0;
int s_timed = -1;                   // a picture for a while: Ok, Error, a change of character
uint64_t s_timedUntil = 0;
bool s_access = false;              // a file is being written

int s_player = -1;                  // the character being played, -1 out of play
uint64_t s_outOfPlaySince = 0;
int s_heartStep = 0;
uint64_t s_heartNext = 0;
unsigned int s_playFrames = 0;      // g_Re1DcPlayFrames when last seen
uint64_t s_playSeen = 0;            // when it last moved

bool load(void) {
    if(s_tried) return s_pictures != nullptr;
    s_tried = true;
    for(int i = 0; i < kDevices; ++i) s_drawn[i] = -1;
    char resolved[260], normalized[260];
    const char *path = ResolveAssetRoot(GAME_DATA_ROOT "data\\vmuscr.bin", resolved, sizeof(resolved));
    path = plat_normalize_path(path, normalized, sizeof(normalized));
    FILE *file = fopen(path, "rb");
    if(!file) return false;
    uint8_t head[8];
    if(fread(head, 1, 8, file) == 8 && memcmp(head, "RE1V", 4) == 0 &&
       (head[4] | (head[5] << 8)) >= PIC_COUNT) {
        uint8_t *pictures = new (std::nothrow) uint8_t[PIC_COUNT * kPictureBytes];
        if(pictures && fread(pictures, kPictureBytes, PIC_COUNT, file) == PIC_COUNT)
            s_pictures = pictures;
        else
            delete[] pictures;
    }
    fclose(file);
    printf("RE1 VMU screen: %s\n", s_pictures ? "pictures loaded" : "no pictures");
    return s_pictures != nullptr;
}

// Put `picture` on every VMU screen that does not show it yet.
void show(int picture) {
    maple_device_t *device;
    for(int i = 0; (device = maple_enum_type(i, MAPLE_FUNC_LCD)) != nullptr; ++i) {
        const int slot = device->port * MAPLE_UNIT_COUNT + device->unit;
        if(slot < 0 || slot >= kDevices || s_drawn[slot] == picture) continue;
        if(vmu_draw_lcd(device, s_pictures + picture * kPictureBytes) == MAPLE_EOK)
            s_drawn[slot] = picture;
    }
}

// In play: the play loop or the status screen ran lately (they count
// g_Re1DcPlayFrames), and no door, death, scene (the camera held by a room
// script) or attract demo is under way.
bool in_play(uint64_t now) {
    if(g_Re1DcPlayFrames != s_playFrames) {
        s_playFrames = g_Re1DcPlayFrames;
        s_playSeen = now;
    }
    const unsigned int busy = MSF_DOOR_TRANSITION | MSF_ROOM_TRANSITION |
                              MSF_PLAYER_DEAD | MSF_CAMERA_LOCK | MSF_FMV_REQUEST;
    return s_playSeen != 0 && now - s_playSeen < 300 &&
           (g_main_state_flags & busy) == 0 &&
           (g_main_state_flags2 & MSF2_ATTRACT_DEMO) == 0;
}

int portrait_of_player(int id) {
    switch(id & 3) {
    case CHAR_JILL: return 1;
    case CHAR_REBECCA: return 2;
    default: return 0;
    }
}

int heart_picture(uint64_t now) {
    if(now >= s_heartNext) {
        s_heartStep = (s_heartStep + 1) & 3;
        s_heartNext = now + 367;
    }
    const int health = g_playerEntity.health;
    const int quarter = g_playerEntity.maxHealth >> 2;
    int level = (health <= 0 || quarter == 0) ? 0 : (health - 1) / quarter;
    const int state = level >= 2 ? 0 : level == 1 ? 1 : 2;
    const int base = (g_playerEntity.healthStatusFlags & 0x22) ? PIC_POISON : PIC_HEART;
    return base + state * 4 + s_heartStep;
}

}  // namespace

// The screen showing character `who` (0 Chris, 1 Jill, 2 Rebecca, 3 Barry)
// asks for its portrait; asked every update, it lapses soon after it stops.
void Re1DcVmuPortrait(int who) {
    if(who < 0 || who > 3) return;
    s_portrait = who;
    s_portraitUntil = timer_ms_gettime64() + 200;
}

// A file is about to be written to a memory card (begin), or has been. The
// game waits on the write, so the picture is sent here, not at the update.
void Re1DcVmuCardWrite(bool begin, bool ok) {
    if(!load()) return;
    s_access = begin;
    if(!begin) {
        s_timed = ok ? PIC_OK : PIC_ERROR;
        s_timedUntil = timer_ms_gettime64() + (ok ? 1000 : 2000);
    }
    show(begin ? PIC_ACCESS : s_timed);
}

// Once an update (main_kos.cpp); `movie` while a film plays.
void Re1DcVmuScreenUpdate(bool movie) {
    if(!load()) return;
    const uint64_t now = timer_ms_gettime64();

    // A change of character in play shows the new one for a while. Out of
    // play for long (the title, a new game) forgets who was played.
    const bool play = !movie && in_play(now);
    if(play) {
        const int who = portrait_of_player(g_playerEntity.id);
        if(s_player >= 0 && who != s_player) {
            s_timed = PIC_PORTRAIT + who;
            s_timedUntil = now + 4000;
        }
        s_player = who;
        s_outOfPlaySince = 0;
    } else if(s_outOfPlaySince == 0) {
        s_outOfPlaySince = now;
    } else if(now - s_outOfPlaySince > 3000) {
        s_player = -1;
    }

    int picture;
    if(s_access)
        picture = PIC_ACCESS;
    else if(s_timed >= 0 && now < s_timedUntil)
        picture = s_timed;
    else if(s_portrait >= 0 && now < s_portraitUntil)
        picture = PIC_PORTRAIT + s_portrait;
    else if(play)
        picture = heart_picture(now);
    else
        picture = PIC_TITLE;
    show(picture);
}
