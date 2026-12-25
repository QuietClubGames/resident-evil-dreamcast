// settings_kos.cpp - the port's settings file on the memory card.
//
// The game's saves are one file each (RE1dat1.dat ...), holding the PC save's
// bytes. The settings the port adds - Game Config, each character's costume
// and the Game Options - are kept apart from them in one small file, RE1sys.dat, on the
// same card: read once at power-on, written when they have changed. A game
// save therefore never carries settings, and a settings file lost or deleted
// costs nothing but the defaults. The Battle Game's top tens follow the
// settings in the same file (BattleResults.cpp), once a run has been saved.
//
// Its icon in the console's memory card manager is Data/SYSICON.BIN on the
// disc, built by dreamcast/tools/make_vmu_icon.py; without that file it gets
// a plain one.
#include "../../src/Globals.h"
#include "../../src/platform/platform.h"
#include "../../src/system/AssetPath.h"
#include <kos.h>
#include <dc/fs_vmu.h>
#include <dc/vmu_pkg.h>
#include <new>
#include <stdio.h>
#include <string.h>

extern void Re1DcLabelSaveFile(const char *path);
extern void Re1DcVmuCardWrite(bool begin, bool ok);

// The memory card icons the disc may carry (Re1DcCardIcon).
#define RE1DC_ICON_SETTINGS 0
#define RE1DC_ICON_CHRIS    1   // Chris's game saves
#define RE1DC_ICON_JILL     2   // Jill's
#define RE1DC_ICON_CHRIS_ARRANGE 3   // the same pulsing green, for Arrange games
#define RE1DC_ICON_JILL_ARRANGE  4
#define RE1DC_ICON_COUNT    5

namespace {

const char kFileName[] = "RE1sys.dat";
const uint8_t kVersion = 1;

// The file's data, after the header KOS adds. Fixed at 32 bytes; new settings
// take reserved bytes, which an older file has as zero.
struct SettingsData {
    char magic[4];                  // "RE1S"
    uint8_t version;
    uint8_t controlType;
    uint8_t unused;                 // was the vibration setting: rumble is to follow
                                    // whether a vibration pack is plugged in
    uint8_t soundMono;
    uint8_t musicVolume;
    uint8_t effectsVolume;
    uint8_t quickTurn;
    uint8_t reloadButton;
    uint8_t costume[3];             // Chris, Jill, Rebecca
    uint8_t autoAimOff;             // 0 (and in older files): auto aim on, as shipped
    // The Game Options (GameOptions.cpp): the next new game's rules, and the
    // portraits. Only read when optionsSet is 1 - an older file has
    // zero there and keeps the defaults.
    uint8_t optionsSet;
    uint8_t difficulty;
    uint8_t enemyVariety;
    uint8_t arrangeBeretta;         // 0: the custom handgun
    uint8_t fastDoors;
    uint8_t freeSaving;
    uint8_t portraits;
    uint8_t barryCostume;           // g_costumeChoice[3]; 0 in older files: his own
    uint8_t injuryMovement;         // g_newGameOptions.injuryMovement; 0 in older files: off
    uint8_t discardType;               // g_newGameOptions.discardType; 0 in older files: the original
    uint8_t grabEscapeOff;          // !g_newGameOptions.grabEscape; 0 in older files: on
    // Battle Options (g_newBattleOptions, g_optBattlePortraits), only read
    // when battleSet is 1 - an older file has zero there, and the battles
    // then start with Game Options' choices. Packed (pack_battle): bits 0-1
    // difficulty, 2-3 enemy variety, 4 fast doors, 5 injury movement,
    // 6 grab escape OFF, 7 portraits type B.
    uint8_t battleSet;
    uint8_t battleOptions;
    uint8_t prototype;              // g_newGameOptions.prototype + 1; 0 in older files: rare
    uint8_t battlePrototype;        // g_newBattleOptions.prototype + 1, the same
    uint8_t bloodGreen;             // g_optBloodGreen; 0 in older files: red
    uint8_t reserved[32 - 21 - 11];
};
static_assert(sizeof(SettingsData) == 32, "the settings file's data is 32 bytes");

// The Battle Game's top tens, after SettingsData in the file once a run has
// been saved; a file without them is the 32 bytes alone.
const unsigned int kBattleSize = 256;
uint8_t s_battle[kBattleSize];
// Master of Knifing's top four, after the Battle Game's top tens.
const unsigned int kKnifeSize = 32;
uint8_t s_knife[kKnifeSize];
bool s_knifeValid = false;
bool s_battleValid = false;

char s_path[32];                    // empty: no memory card
char s_root[32];                    // the card's folder, e.g. "/vmu/a1/"
SettingsData s_onCard;              // what the card holds, to skip writes that change nothing
bool s_onCardValid = false;

uint8_t clamp_byte(int value, int low, int high) {
    return (uint8_t)(value < low ? low : value > high ? high : value);
}

uint8_t pack_battle() {
    const Re1DcGameOptions &o = g_newBattleOptions;
    return (uint8_t)(clamp_byte(o.difficulty, 0, 2) | clamp_byte(o.enemyVariety, 0, 2) << 2 |
                     (o.fastDoors ? 0x10 : 0) | (o.injuryMovement ? 0x20 : 0) |
                     (o.grabEscape ? 0 : 0x40) | (g_optBattlePortraits ? 0x80 : 0));
}

void unpack_battle(uint8_t v) {
    Re1DcGameOptions &o = g_newBattleOptions;
    o.difficulty = clamp_byte(v & 3, 0, 2);
    o.enemyVariety = clamp_byte(v >> 2 & 3, 0, 2);
    o.fastDoors = (v & 0x10) != 0;
    o.injuryMovement = (v & 0x20) != 0;
    o.grabEscape = (v & 0x40) == 0;
    g_optBattlePortraits = (v & 0x80) != 0;
}

SettingsData current() {
    SettingsData data;
    memset(&data, 0, sizeof(data));
    memcpy(data.magic, "RE1S", 4);
    data.version = kVersion;
    data.controlType = clamp_byte(g_optControlType, 0, 3);
    data.soundMono = g_optSoundMono ? 1 : 0;
    data.musicVolume = clamp_byte(g_optMusicVolume, 0, 10);
    data.effectsVolume = clamp_byte(g_optEffectsVolume, 0, 10);
    data.quickTurn = g_optQuickTurn ? 1 : 0;
    data.reloadButton = g_optReloadButton ? 1 : 0;
    for(int i = 0; i < 3; ++i)
        data.costume[i] = g_costumeChoice[i];
    data.barryCostume = g_costumeChoice[3];
    data.autoAimOff = g_aimReticleEnabled ? 0 : 1;
    data.optionsSet = 1;
    data.difficulty = clamp_byte(g_newGameOptions.difficulty, 0, 2);
    data.enemyVariety = clamp_byte(g_newGameOptions.enemyVariety, 0, 2);
    data.arrangeBeretta = g_newGameOptions.arrangeHandgun ? 0 : 1;
    data.fastDoors = g_newGameOptions.fastDoors ? 1 : 0;
    data.freeSaving = g_newGameOptions.freeSaving ? 1 : 0;
    data.portraits = g_optPortraits ? 1 : 0;
    data.injuryMovement = g_newGameOptions.injuryMovement ? 1 : 0;
    data.discardType = clamp_byte(g_newGameOptions.discardType, 0, 2);
    data.grabEscapeOff = g_newGameOptions.grabEscape ? 0 : 1;
    data.battleSet = 1;
    data.battleOptions = pack_battle();
    data.prototype = (uint8_t)(clamp_byte(g_newGameOptions.prototype, 0, 2) + 1);
    data.battlePrototype = (uint8_t)(clamp_byte(g_newBattleOptions.prototype, 0, 2) + 1);
    data.bloodGreen = g_optBloodGreen ? 1 : 0;
    return data;
}

void apply(const SettingsData &data) {
    g_optControlType = data.controlType & 3;
    g_aimReticleEnabled = data.autoAimOff ? 0 : 1;
    g_optSoundMono = data.soundMono != 0;
    g_optMusicVolume = clamp_byte(data.musicVolume, 0, 10);
    g_optEffectsVolume = clamp_byte(data.effectsVolume, 0, 10);
    g_optQuickTurn = data.quickTurn != 0;
    g_optReloadButton = data.reloadButton != 0;
    // A costume the disc no longer has falls back to the game's own outfit
    // when its files are looked for (ExtraCostumeReplaces).
    for(int i = 0; i < 3; ++i)
        g_costumeChoice[i] = data.costume[i];
    g_costumeChoice[3] = data.barryCostume;
    if(data.optionsSet == 1) {
        g_newGameOptions.difficulty = clamp_byte(data.difficulty, 0, 2);
        g_newGameOptions.enemyVariety = clamp_byte(data.enemyVariety, 0, 2);
        g_newGameOptions.arrangeHandgun = data.arrangeBeretta ? 0 : 1;
        g_newGameOptions.fastDoors = data.fastDoors != 0;
        g_newGameOptions.freeSaving = data.freeSaving != 0;
        g_optPortraits = data.portraits != 0;
        g_newGameOptions.injuryMovement = data.injuryMovement != 0;
        g_newGameOptions.discardType = clamp_byte(data.discardType, 0, 2);
        g_newGameOptions.grabEscape = data.grabEscapeOff == 0;
        if(data.battleSet != 1) {
            g_newBattleOptions = g_newGameOptions;
            g_optBattlePortraits = g_optPortraits;
        }
    }
    if(data.battleSet == 1)
        unpack_battle(data.battleOptions);
    g_newGameOptions.prototype = data.prototype ? clamp_byte(data.prototype - 1, 0, 2) : 1;
    g_newBattleOptions.prototype = data.battlePrototype ? clamp_byte(data.battlePrototype - 1, 0, 2) : 1;
    g_optBloodGreen = data.bloodGreen != 0;
}

// The memory card icons, from the disc (make_vmu_icon.py):
// u16 frames, u16 speed, u16 palette[16], 512 bytes a frame. Read once each.
struct Icon {
    const char *file;
    bool tried;
    int frames;
    int speed;
    uint16_t palette[16];
    uint8_t *bitmaps;
};
Icon s_icons[RE1DC_ICON_COUNT] = {
    { GAME_DATA_ROOT "data\\sysicon.bin", false, 0, 0, {}, nullptr },
    { GAME_DATA_ROOT "data\\savechr.bin", false, 0, 0, {}, nullptr },
    { GAME_DATA_ROOT "data\\savejil.bin", false, 0, 0, {}, nullptr },
    { GAME_DATA_ROOT "data\\savechrg.bin", false, 0, 0, {}, nullptr },
    { GAME_DATA_ROOT "data\\savejilg.bin", false, 0, 0, {}, nullptr },
};

Icon *load_icon(int which) {
    Icon &icon = s_icons[which];
    if(icon.tried) return icon.bitmaps ? &icon : nullptr;
    icon.tried = true;
    char resolved[260], normalized[260];
    const char *path = ResolveAssetRoot(icon.file, resolved, sizeof(resolved));
    path = plat_normalize_path(path, normalized, sizeof(normalized));
    FILE *file = fopen(path, "rb");
    if(!file) return nullptr;
    uint16_t head[18];
    // At most 3 frames: the console's memory card manager shows a file with
    // more as damaged.
    if(fread(head, 2, 18, file) == 18 && head[0] >= 1 && head[0] <= 3) {
        uint8_t *bitmaps = new (std::nothrow) uint8_t[512 * head[0]];
        if(bitmaps && fread(bitmaps, 512, head[0], file) == head[0]) {
            icon.frames = head[0];
            icon.speed = head[1];
            memcpy(icon.palette, head + 2, sizeof(icon.palette));
            icon.bitmaps = bitmaps;
        } else {
            delete[] bitmaps;
        }
    }
    fclose(file);
    return icon.bitmaps ? &icon : nullptr;
}

// A plain icon for the settings file when the disc has none: dark grey with
// a light border.
uint8_t s_plainIcon[512];
const uint16_t kPlainPalette[16] = { 0xF222, 0xFBBB };

void plain_icon(vmu_pkg_t *header) {
    for(int y = 0; y < 32; ++y)
        for(int x = 0; x < 32; x += 2) {
            const int a = (y == 0 || y == 31 || x == 0) ? 1 : 0;
            const int b = (y == 0 || y == 31 || x + 1 == 31) ? 1 : 0;
            s_plainIcon[y * 16 + x / 2] = (uint8_t)((a << 4) | b);
        }
    header->icon_cnt = 1;
    header->icon_anim_speed = 0;
    memcpy(header->icon_pal, kPlainPalette, sizeof(header->icon_pal));
    header->icon_data = s_plainIcon;
}

}  // namespace

// Put icon `which` (RE1DC_ICON_*) in a memory card file's header. False if
// the disc does not have it; the header is then left as it was.
bool Re1DcCardIcon(int which, vmu_pkg_t *header) {
    if(which < 0 || which >= RE1DC_ICON_COUNT) return false;
    Icon *icon = load_icon(which);
    if(!icon) return false;
    header->icon_cnt = icon->frames;
    header->icon_anim_speed = icon->speed;
    memcpy(header->icon_pal, icon->palette, sizeof(header->icon_pal));
    header->icon_data = icon->bitmaps;
    return true;
}

// The memory card the saves go to, e.g. "/vmu/a1/" (main_kos.cpp).
void Re1DcSettingsUseCard(const char *root) {
    snprintf(s_path, sizeof(s_path), "%s%s", root, kFileName);
    snprintf(s_root, sizeof(s_root), "%s", root);
    s_onCardValid = false;      // a card just chosen holds nothing of ours yet
}

// No card: the settings are kept for this session only.
void Re1DcSettingsNoCard(void) {
    s_path[0] = 0;
    s_root[0] = 0;
    s_onCardValid = false;
}

// Another file of the port's on the same card, read whole: the Battle
// Game's rankings as earlier discs kept them, RE1bat.dat (BattleResults.cpp).
// False when there is no card or no such file.
bool Re1DcCardRead(const char *name, void *data, unsigned int size) {
    if(!s_root[0]) return false;
    char path[64];
    snprintf(path, sizeof(path), "%s%s", s_root, name);
    file_t file = fs_open(path, O_RDONLY);
    if(file == FILEHND_INVALID) return false;
    const ssize_t got = fs_read(file, data, size);
    fs_close(file);
    return got == (ssize_t)size;
}

// Read the settings file, if there is one, over the defaults already set.
void Re1DcSettingsLoad(void) {
    if(!s_path[0]) return;
    file_t file = fs_open(s_path, O_RDONLY);
    if(file == FILEHND_INVALID) {
        printf("RE1 settings: none on the card yet\n");
        return;
    }
    struct {
        SettingsData data;
        uint8_t battle[kBattleSize];
        uint8_t knife[kKnifeSize];
    } whole;
    memset(&whole, 0, sizeof(whole));
    const ssize_t got = fs_read(file, &whole, sizeof(whole));
    fs_close(file);
    if(got < 12 || memcmp(whole.data.magic, "RE1S", 4) != 0 || whole.data.version == 0) {
        printf("RE1 settings: %s is not a settings file; ignored\n", s_path);
        return;
    }
    apply(whole.data);
    s_onCard = current();
    s_onCardValid = true;
    if(got >= (ssize_t)(sizeof(whole) - kKnifeSize)) {
        memcpy(s_battle, whole.battle, kBattleSize);
        s_battleValid = true;
    }
    if(got >= (ssize_t)sizeof(whole)) {
        memcpy(s_knife, whole.knife, kKnifeSize);
        s_knifeValid = true;
    }
    printf("RE1 settings: loaded from %s%s\n", s_path, s_battleValid ? " (with battle ranks)" : "");
}

namespace {

// Write the settings file: the settings, and the top tens if there are any.
bool write_settings(const SettingsData &data) {
    vmu_pkg_t header;
    memset(&header, 0, sizeof(header));
    strcpy(header.desc_short, "RE1 SETTINGS");
    strcpy(header.desc_long, "Resident Evil 1 settings");
    strcpy(header.app_id, "RE1DC");
    if(!Re1DcCardIcon(RE1DC_ICON_SETTINGS, &header)) plain_icon(&header);
    header.eyecatch_type = VMUPKG_EC_NONE;

    Re1DcLabelSaveFile(nullptr);    // the card's contents are about to change
    Re1DcVmuCardWrite(true, false);
    file_t file = fs_open(s_path, O_WRONLY | O_TRUNC);
    if(file == FILEHND_INVALID) {
        Re1DcVmuCardWrite(false, false);
        printf("RE1 settings: could not open %s for writing\n", s_path);
        return false;
    }
    bool ok = fs_vmu_set_header(file, &header) >= 0 &&
              fs_write(file, &data, sizeof(data)) == (ssize_t)sizeof(data);
    // The top tens come first, blank if there are none, when the top four follow.
    if(ok && (s_battleValid || s_knifeValid))
        ok = fs_write(file, s_battle, kBattleSize) == (ssize_t)kBattleSize;
    if(ok && s_knifeValid)
        ok = fs_write(file, s_knife, kKnifeSize) == (ssize_t)kKnifeSize;
    ok = fs_close(file) >= 0 && ok;
    Re1DcVmuCardWrite(false, ok);
    if(ok) {
        s_onCard = data;
        s_onCardValid = true;
        printf("RE1 settings: saved to %s\n", s_path);
    } else {
        printf("RE1 settings: writing %s failed\n", s_path);
    }
    return ok;
}

}  // namespace

// Write the settings file to the card just chosen (main_kos.cpp,
// Re1DcCardChoose), with the settings and top tens as they are now.
bool Re1DcSettingsCreate(void) {
    return s_path[0] && write_settings(current());
}

// Write the settings file if the settings differ from what the card holds.
void Re1DcSettingsSave(void) {
    if(!s_path[0]) return;
    const SettingsData data = current();
    if(s_onCardValid && memcmp(&data, &s_onCard, sizeof(data)) == 0) return;
    write_settings(data);
}

// The Battle Game's top tens from the settings file (BattleResults.cpp).
// False when the file has none yet.
bool Re1DcSettingsBattleRanks(void *data, unsigned int size) {
    if(!s_battleValid || size > kBattleSize) return false;
    memcpy(data, s_battle, size);
    return true;
}

// Keep the top tens in the settings file and write it now, with the
// settings as they are. False when there is no card or the write failed.
bool Re1DcSettingsSaveBattleRanks(const void *data, unsigned int size) {
    if(!s_path[0] || size > kBattleSize) return false;
    memset(s_battle, 0, kBattleSize);
    memcpy(s_battle, data, size);
    s_battleValid = true;
    return write_settings(current());
}

// Master of Knifing's top four, the same way (KnifeMode.cpp).
bool Re1DcSettingsKnifeRanks(void *data, unsigned int size) {
    if(!s_knifeValid || size > kKnifeSize) return false;
    memcpy(data, s_knife, size);
    return true;
}

bool Re1DcSettingsSaveKnifeRanks(const void *data, unsigned int size) {
    if(!s_path[0] || size > kKnifeSize) return false;
    memset(s_knife, 0, kKnifeSize);
    memcpy(s_knife, data, size);
    s_knifeValid = true;
    return write_settings(current());
}
