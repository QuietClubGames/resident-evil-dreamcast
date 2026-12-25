// Isolated live-opening test entry. It uses the PC game's own asset loader,
// game_start, event VM and renderer; the shipped replay CDI is untouched.
#include "../../src/Globals.h"
#include "../../src/marni/MarniSystem.h"
#include "../../src/marni/MarniSound.h"
#include "../../src/platform/platform.h"
#include "../../src/system/AssetPath.h"
#include <kos.h>
#include <kos/genwait.h>
#include <dc/vblank.h>
#include <dc/pvr.h>
#include <dc/fs_vmu.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>
#include <new>
#include <string.h>
#include <stdio.h>

extern void Re1DcInstallHardwareDiagnostics(void);
extern void Re1DcSampleHardwareMemory(uint32_t update);
extern void Re1DcSampleHeapAtRoomChange(void);
[[noreturn]] extern void Re1DcReportOutOfMemory(void);
extern volatile uint32_t g_Re1DcHeapFree;
extern volatile uint32_t g_Re1DcHeapLargest;
extern void Re1DcRenderBudgetStats(uint32_t out[6]);
extern uint32_t Re1DcTrimmedTextureBytes(void);
extern uint32_t Re1DcTextureRegionFallbacks(void);
extern uint32_t Re1DcAudioStreamedBanks(void);
extern uint32_t Re1DcAudioStreamUnderrunFrames(void);
extern void Re1DcLastPvrTimings(uint32_t *waitMs, uint32_t *submitMs,
                                uint32_t *listCalls);
extern void Re1DcTextureStats(uint32_t out[16]);
extern void Re1DcTextureFootprint(uint32_t out[5]);
extern void Re1DcFileStats(uint32_t out[4]);
extern void EffectRenderStatsForDiagnostics(unsigned int out[7]);
extern void EffectSpawnStatsForDiagnostics(unsigned int out[5]);
extern void RoomMaskStatsForDiagnostics(unsigned int out[4]);
extern void TextureCLUTCacheStatsForDiagnostics(unsigned int out[2]);
extern unsigned int EffectPageUploadFailuresForDiagnostics(void);
extern volatile uint32_t g_Re1DcTextureFailCount;
extern kthread_t *Re1DcRunningTaskThread(void);
[[noreturn]] extern void Re1DcReportStalledUpdate(uint32_t pc, uint32_t pr, uint32_t sp);
volatile int g_Re1DcWaitingForVoice = 0;     // voice_load_and_play is waiting out the last line

bool g_Re1DcShowDiagnostics = false;
// Which overlay page is up: 0 memory and loading, 1 the frame profile. Both
// triggers + Y steps hidden -> 0 -> 1 -> hidden. The profile has a page of
// its own because every letter is a sprite: one page of everything ran past
// the frame's sprite budget and cut the last lines off.
int g_Re1DcDiagnosticsPage = 0;

// Frame profiler. RE1DC_PHASE(n) in the shared code calls Re1DcPhaseMark,
// which charges the time since the previous mark to phase n:
//   0 game logic (the task scheduler)     1 2D drawn before the 3D pass
//   2 model transform, lighting, collect  3 model depth sort
//   4 model and scene-sprite submission   5 2D drawn after the 3D pass
//   6 PowerVR present                     7 the rest of the update
// g_Re1DcSlowFrame holds the slowest update since the current camera came
// up (eight phases, then the total; microseconds). It is only updated
// while the overlay is hidden, because drawing the overlay is itself
// expensive: play through the slow spot, then open the overlay there to read
// what the slow frame was made of.
uint32_t g_Re1DcPhaseUs[8] = {};
uint32_t g_Re1DcSlowFrame[9] = {};
// The pace of play on the current camera, overlay hidden, after its first 45
// updates: average and longest ms from one update's start to the next, how
// many of those were over 34 ms, and how many were measured.
uint32_t g_Re1DcRoomPace[4] = {};
// The average update on the current camera, laid out as g_Re1DcSlowFrame.
uint32_t g_Re1DcMeanFrame[9] = {};
static uint64_t s_phaseLast = 0;

// The last camera cut's parts (cut_set, Room.cpp), microseconds: the mask
// set-up (StMask), the camera's sprites, the camera, the background's unpack,
// its upload, the sprite flags.
uint32_t g_Re1DcCutUs[10] = {};   // + [6] convert [7] wait [8] load [9] 1 in place, 2 made anew
uint32_t Re1DcNowUs(void) { return (uint32_t)timer_us_gettime64(); }

void Re1DcPhaseMark(int phase) {
    const uint64_t now = timer_us_gettime64();
    if(phase >= 0 && phase < 8)
        g_Re1DcPhaseUs[phase] += (uint32_t)(now - s_phaseLast);
    s_phaseLast = now;
}

// Inside game logic, RE1DC_LOGIC(n) (game_loop) charges the time since the
// previous logic mark to part n:
//   0 room scripts and events   1 camera switch check   2 enemy updates
//   3 player update             4 scene preparation (joint matrices, model
//                                 and sprite queuing, 2D effects)
//   5 what game_loop does between the camera check and the enemies (menu
//     and map buttons, doors, the aim and action checks)
// The rest of phase 0 is the other tasks and the scheduler itself.
// g_Re1DcSlowLogic is the slowest update's split, g_Re1DcMeanLogic the
// average's, both per camera like g_Re1DcSlowFrame (microseconds).
uint32_t g_Re1DcLogicUs[6] = {};
uint32_t g_Re1DcSlowLogic[6] = {};
uint32_t g_Re1DcMeanLogic[6] = {};
static uint64_t s_logicLast = 0;

void Re1DcLogicMark(int part) {
    const uint64_t now = timer_us_gettime64();
    if(part >= 0 && part < 6)
        g_Re1DcLogicUs[part] += (uint32_t)(now - s_logicLast);
    s_logicLast = now;
}
// Inside scene preparation (logic part 4), RE1DC_SCENE(n) charges the time
// since the previous scene mark to part n:
//   0 ground shadows (DrawFadeSpr)    1 room object update
//   2 room object queuing             3 enemy joint matrices
//   4 enemy model queuing             5 player joint matrices
//   6 player model queuing            7 2D effects and room sprites
// Slowest and average per camera, kept with the logic split above.
uint32_t g_Re1DcSceneUs[8] = {};
uint32_t g_Re1DcSlowScene[8] = {};
uint32_t g_Re1DcMeanScene[8] = {};
static uint64_t s_sceneLast = 0;

void Re1DcSceneMark(int part) {
    const uint64_t now = timer_us_gettime64();
    if(part >= 0 && part < 8)
        g_Re1DcSceneUs[part] += (uint32_t)(now - s_sceneLast);
    s_sceneLast = now;
}
// Inside the model pass, RE1DC_DRAW(n) charges the time since the previous
// draw mark to part n:
//   0 model vertices transformed and lit (in XF)
//   1 model triangles culled and collected (in XF)
//   2 the rest of the submission walk (in DRW)
//   3 model triangles handed to the PowerVR queue (in DRW)
//   4 room masks and shadows drawn between them (in DRW)
// Running totals the profile turns into per-update figures (the change across
// one update): RE1DC_COUNTER_* in platform.h names them.
volatile uint32_t g_Re1DcCounters[RE1DC_COUNTER_COUNT] = {};
uint32_t g_Re1DcSlowCounters[RE1DC_COUNTER_COUNT] = {};
uint32_t g_Re1DcMeanCounters[RE1DC_COUNTER_COUNT] = {};
// A running average of the whole update (all phases), whatever is on screen,
// menus and films included: each update moves it a sixteenth of the way to
// its own time. Microseconds. For sampling any screen from outside (the
// emulator harness), where the per-camera profile would mix screens.
volatile uint32_t g_Re1DcRecentUpdateUs = 0;
volatile uint32_t g_Re1DcRecentPhaseUs[8] = {};     // the same, phase by phase
uint32_t g_Re1DcDrawUs[5] = {};
uint32_t g_Re1DcSlowDraw[5] = {};
uint32_t g_Re1DcMeanDraw[5] = {};
static uint64_t s_drawLast = 0;

void Re1DcDrawMark(int part) {
    const uint64_t now = timer_us_gettime64();
    if(part >= 0 && part < 5)
        g_Re1DcDrawUs[part] += (uint32_t)(now - s_drawLast);
    s_drawLast = now;
}
bool g_Re1DcDebugMenuCombo = false;
uint32_t g_Re1DcTextureSnapshot[16] = {};
uint32_t g_Re1DcFootprintSnapshot[5] = {};
uint32_t g_Re1DcRoomsEntered = 0;
uint32_t g_Re1DcCurrentRoomVisit = 0;
uint32_t g_Re1DcLastUpdateMs = 0;
// Last completed menu-item load and model build, shown only in the opt-in HUD.
// This is event data, not a per-frame log, so it does not burden normal play.
uint32_t g_Re1DcLastItemLoad[6] = {}; // id, bytes, read ms, build ms, file bad, texture fails
uint32_t g_Re1DcLastItemBuild[5] = {}; // objects, page ready, STP ready, store fails, create fails
uint32_t g_Re1DcLastDoorLoad[6] = {}; // type, bytes, read ms, build ms, file bad, texture fails

void Re1DcRecordItemLoad(uint32_t id, uint32_t bytes, uint32_t readMs,
                         uint32_t buildMs, uint32_t fileBad,
                         uint32_t textureFails) {
    g_Re1DcLastItemLoad[0] = id;
    g_Re1DcLastItemLoad[1] = bytes;
    g_Re1DcLastItemLoad[2] = readMs;
    g_Re1DcLastItemLoad[3] = buildMs;
    g_Re1DcLastItemLoad[4] = fileBad;
    g_Re1DcLastItemLoad[5] = textureFails;
    if(fileBad || textureFails || readMs >= 250 || buildMs >= 250)
        printf("RE1 item load: id=%lu bytes=%lu read=%lu ms build=%lu ms "
               "file_bad=%lu texture_fails=%lu\n",
               (unsigned long)id, (unsigned long)bytes,
               (unsigned long)readMs, (unsigned long)buildMs,
               (unsigned long)fileBad, (unsigned long)textureFails);
}

void Re1DcRecordItemBuild(uint32_t objects, uint32_t pageReady,
                          uint32_t stpReady, uint32_t storeFails,
                          uint32_t createFails) {
    g_Re1DcLastItemBuild[0] = objects;
    g_Re1DcLastItemBuild[1] = pageReady;
    g_Re1DcLastItemBuild[2] = stpReady;
    g_Re1DcLastItemBuild[3] = storeFails;
    g_Re1DcLastItemBuild[4] = createFails;
    if(!objects || !pageReady || storeFails || createFails)
        printf("RE1 item model: objects=%lu page=%lu stp=%lu "
               "store_fails=%lu create_fails=%lu\n",
               (unsigned long)objects, (unsigned long)pageReady,
               (unsigned long)stpReady, (unsigned long)storeFails,
               (unsigned long)createFails);
}

void Re1DcRecordDoorLoad(uint32_t type, uint32_t bytes, uint32_t readMs,
                         uint32_t buildMs, uint32_t fileBad,
                         uint32_t textureFails) {
    g_Re1DcLastDoorLoad[0] = type;
    g_Re1DcLastDoorLoad[1] = bytes;
    g_Re1DcLastDoorLoad[2] = readMs;
    g_Re1DcLastDoorLoad[3] = buildMs;
    g_Re1DcLastDoorLoad[4] = fileBad;
    g_Re1DcLastDoorLoad[5] = textureFails;
    if(fileBad || textureFails || readMs >= 250 || buildMs >= 250)
        printf("RE1 door load: type=%lu bytes=%lu read=%lu ms build=%lu ms "
               "file_bad=%lu texture_fails=%lu\n",
               (unsigned long)type, (unsigned long)bytes,
               (unsigned long)readMs, (unsigned long)buildMs,
               (unsigned long)fileBad, (unsigned long)textureFails);
}

// An independent heartbeat distinguishes a stalled game update from an event
// script that is still running but waiting for a voice/message flag.
// Where the game thread was on each of the seconds before a stall is reported.
volatile uint32_t g_Re1DcStallTrail[12 * 4];
static volatile uint32_t s_updateStarted;
static volatile uint32_t s_updateFinished;
static kthread_t *s_gameThread = nullptr;
static void *opening_watchdog(void *) {
    uint32_t lastReported = 0;
    uint32_t lastStarted = 0;
    unsigned int stalledSeconds = 0;
    while(!g_bQuitFlag) {
        thd_sleep(1000);
        if(s_updateStarted != s_updateFinished &&
           s_updateStarted != lastReported) {
            printf("RE1 live: update %lu still in main_loop\n",
                   (unsigned long)s_updateStarted);
            lastReported = s_updateStarted;
        }
        if(s_updateStarted != s_updateFinished) {
            stalledSeconds = s_updateStarted == lastStarted && !g_Re1DcWaitingForVoice
                           ? stalledSeconds + 1 : 1;
            lastStarted = s_updateStarted;
            {
                kthread_t *now = Re1DcRunningTaskThread();
                if(!now) now = s_gameThread;
                if(now) {
                    volatile uint32_t *row = &g_Re1DcStallTrail[(stalledSeconds % 12) * 4];
                    row[0] = now->context.pc;
                    row[1] = now->context.pr;
                    row[2] = now->context.r[15];
                    row[3] = (uint32_t)now->state;
                }
            }
            if(stalledSeconds >= 12) {
                // Where the stuck game thread was when it was last switched out.
                kthread_t *stuck = Re1DcRunningTaskThread();
                if(!stuck) stuck = s_gameThread;
                const irq_context_t *where = stuck ? &stuck->context : nullptr;
                Re1DcReportStalledUpdate(where ? where->pc : 0, where ? where->pr : 0,
                                         where ? where->r[15] : 0);
            }
        } else {
            stalledSeconds = 0;
            lastStarted = s_updateStarted;
        }
    }
    return nullptr;
}

// The save files' memory-card icon: "RE1" in white on dark red, 32x32 at four
// bits per pixel (two pixels per byte, left pixel in the high nibble).
static void build_save_icon(uint8_t icon[512]) {
    static const uint8_t glyphs[3][7] = {
        {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11},   // R
        {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F},   // E
        {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},   // 1
    };
    uint8_t pixels[32][32];
    memset(pixels, 1, sizeof(pixels));
    for(int glyph = 0; glyph < 3; ++glyph)
        for(int row = 0; row < 7; ++row)
            for(int column = 0; column < 5; ++column) {
                if(!(glyphs[glyph][row] & (0x10 >> column))) continue;
                const int x = 1 + glyph * 11 + column * 2;
                const int y = 9 + row * 2;
                pixels[y][x] = pixels[y][x + 1] = 2;
                pixels[y + 1][x] = pixels[y + 1][x + 1] = 2;
            }
    for(int y = 0; y < 32; ++y)
        for(int x = 0; x < 32; x += 2)
            icon[y * 16 + x / 2] =
                (uint8_t)((pixels[y][x] << 4) | pixels[y][x + 1]);
}

// The header KOS wraps around every file written to a memory card. Its
// descriptions are what the console's memory card manager displays, so each
// save is labelled with its own file name (RE1dat1.dat, RE1dat2.dat, ...)
// just before it is written.
// Memory card icons on the disc (settings_kos.cpp).
#define RE1DC_ICON_CHRIS 1
#define RE1DC_ICON_JILL  2
#define RE1DC_ICON_CHRIS_ARRANGE 3
#define RE1DC_ICON_JILL_ARRANGE  4
extern bool Re1DcCardIcon(int which, vmu_pkg_t *header);
static vmu_pkg_t s_saveHeader;
static uint8_t s_saveIcon[512];
static bool s_saveHeaderReady = false;

// Names of the files on the memory card, so that asking whether a save slot
// exists costs one directory read for all eight slots. Opening a file that is
// not there makes KOS read the card's whole directory - about a third of a
// second each time - and the title screen, the save/load screen and the debug
// slot list all probe every slot. The list is re-read when it is more than
// two seconds old (the card may have been swapped) or after a save.
static char s_cardNames[200][13];
static int s_cardNameCount = -1;
static char s_cardDirectory[16];
static uint64_t s_cardReadMs;

bool Re1DcSaveFileExists(const char *path) {
    // Only memory card paths are answered here; anything else is fopen's.
    if(!path || strncmp(path, "/vmu/", 5) != 0) return true;
    const char *name = strrchr(path, '/');
    const size_t directoryLength = (size_t)(name - path);
    if(directoryLength < 6 || directoryLength >= sizeof(s_cardDirectory))
        return true;
    char directory[sizeof(s_cardDirectory)];
    memcpy(directory, path, directoryLength);
    directory[directoryLength] = 0;
    ++name;

    const uint64_t now = timer_ms_gettime64();
    if(s_cardNameCount < 0 || strcmp(directory, s_cardDirectory) != 0 ||
       now - s_cardReadMs > 2000) {
        s_cardNameCount = -1;
        file_t handle = fs_open(directory, O_RDONLY | O_DIR);
        if(handle == FILEHND_INVALID) return true;
        int count = 0;
        bool complete = true;
        while(const dirent_t *entry = fs_readdir(handle)) {
            if(count == 200) { complete = false; break; }
            snprintf(s_cardNames[count++], sizeof(s_cardNames[0]), "%s",
                     entry->name);
        }
        fs_close(handle);
        if(!complete) return true;
        s_cardNameCount = count;
        strcpy(s_cardDirectory, directory);
        s_cardReadMs = timer_ms_gettime64();
    }
    for(int i = 0; i < s_cardNameCount; ++i)
        if(strcmp(s_cardNames[i], name) == 0) return true;
    return false;
}

// ---------------------------------------------------------------------------
// The memory card in use - port addition. A slot is port * 2 + unit - 1:
// 0 A-1, 1 A-2, 2 B-1 ... 7 D-2, a VMU in the controller's first or second
// socket. CardSelect.cpp asks the player which one; the saves
// (SaveLoadScreen.cpp's save root) and the settings file (settings_kos.cpp)
// then go there.
// ---------------------------------------------------------------------------
void Re1DcLabelSaveFile(const char *path);
int g_Re1DcCardPick = 0;            // no card held the settings at power-on
static int s_cardSlot = -1;         // the card in use, -1 none
static char s_noCardRoot[64];       // the save root with no card (the disc: saving fails)

static maple_device_t *card_device(int slot) {
    if(slot < 0 || slot > 7) return nullptr;
    maple_device_t *dev = maple_enum_dev(slot / 2, slot % 2 + 1);
    return dev && (dev->info.functions & MAPLE_FUNC_MEMCARD) ? dev : nullptr;
}

static void card_header_setup(void) {
    if(s_saveHeaderReady) return;
    build_save_icon(s_saveIcon);
    memset(&s_saveHeader, 0, sizeof(s_saveHeader));
    strcpy(s_saveHeader.app_id, "RE1DC");
    s_saveHeader.icon_cnt = 1;
    s_saveHeader.icon_anim_speed = 0;
    s_saveHeader.eyecatch_type = VMUPKG_EC_NONE;
    s_saveHeader.icon_pal[0] = 0xF000;    // ARGB4444: black
    s_saveHeader.icon_pal[1] = 0xFA00;    // dark red
    s_saveHeader.icon_pal[2] = 0xFFFF;    // white
    s_saveHeader.icon_data = s_saveIcon;
    s_saveHeaderReady = true;
    Re1DcLabelSaveFile("RE1dat");
}

extern void Re1DcSettingsUseCard(const char *root);
extern bool Re1DcSettingsCreate(void);
extern void Re1DcSettingsNoCard(void);

static void card_use(int slot) {
    char root[16];
    snprintf(root, sizeof(root), "/vmu/%c%d/", 'a' + slot / 2, slot % 2 + 1);
    SetSaveRoot(root);
    Re1DcSettingsUseCard(root);
    s_cardSlot = slot;
}

// Which slots hold a memory card now (bit = slot).
unsigned int Re1DcCardsPresent(void) {
    unsigned int mask = 0;
    for(int slot = 0; slot < 8; ++slot)
        if(card_device(slot)) mask |= 1u << slot;
    return mask;
}

// The card's free blocks, or -1 when it cannot be read (not formatted).
int Re1DcCardFreeBlocks(int slot) {
    maple_device_t *dev = card_device(slot);
    if(!dev) return -1;
    vmu_root_t root;
    if(vmufs_root_read(dev, &root) < 0) return -1;
    return vmufs_free_blocks(dev);
}

int Re1DcCardInUse(void) {
    return s_cardSlot;
}

void Re1DcCardNone(void);

// Use the card in `slot` from now on, and write the settings file to it.
// False when that fails (a full card): the card before stays in use.
bool Re1DcCardChoose(int slot) {
    if(!card_device(slot)) return false;
    const int before = s_cardSlot;
    card_use(slot);
    if(Re1DcSettingsCreate()) {
        g_Re1DcCardPick = 0;
        return true;
    }
    if(before >= 0) card_use(before);
    else Re1DcCardNone();
    return false;
}

// Play without a card: nothing is saved (SaveLoadScreen.cpp fails as it
// always did with none). Asked again at the next power-on.
void Re1DcCardNone(void) {
    SetSaveRoot(s_noCardRoot);
    Re1DcSettingsNoCard();
    s_cardSlot = -1;
    g_Re1DcCardPick = 0;
}

void Re1DcLabelSaveFile(const char *path) {
    s_cardNameCount = -1;   // a save is about to change the card's contents
    if(!s_saveHeaderReady || !path) return;
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    memset(s_saveHeader.desc_short, 0, sizeof(s_saveHeader.desc_short));
    memset(s_saveHeader.desc_long, 0, sizeof(s_saveHeader.desc_long));
    // Whose game it is: Chris's or Jill's (Rebecca's part is Chris's game).
    // The memory card manager shows that character's icon (Data/SAVECHR.BIN,
    // Data/SAVEJIL.BIN on the disc; settings_kos.cpp) and name, and the slot
    // the file is (RE1dat<N>.dat). An Arrange game's icon pulses green
    // instead of blue (Data/SAVECHRG.BIN, Data/SAVEJILG.BIN), when the disc
    // has them.
    const bool jill = g_SelectedCharactedId == 1;
    const bool arrange = g_arrangeMode != 0 && g_battleMode == 0;
    if(!(arrange && Re1DcCardIcon(jill ? RE1DC_ICON_JILL_ARRANGE : RE1DC_ICON_CHRIS_ARRANGE,
                                  &s_saveHeader)) &&
       !Re1DcCardIcon(jill ? RE1DC_ICON_JILL : RE1DC_ICON_CHRIS, &s_saveHeader)) {
        s_saveHeader.icon_cnt = 1;
        s_saveHeader.icon_anim_speed = 0;
        memset(s_saveHeader.icon_pal, 0, sizeof(s_saveHeader.icon_pal));
        s_saveHeader.icon_pal[0] = 0xF000;    // ARGB4444: black
        s_saveHeader.icon_pal[1] = 0xFA00;    // dark red
        s_saveHeader.icon_pal[2] = 0xFFFF;    // white
        s_saveHeader.icon_data = s_saveIcon;
    }
    // The card stores 16 and 32 characters.
    const char *who = jill ? "Jill" : "Chris";
    snprintf(s_saveHeader.desc_short, 17, "RE1 %s", jill ? "JILL" : "CHRIS");
    if(strncmp(name, "RE1dat", 6) == 0 && name[6] >= '0' && name[6] <= '9')
        snprintf(s_saveHeader.desc_long, 33, "Resident Evil 1 %s, save %c", who, name[6]);
    else
        snprintf(s_saveHeader.desc_long, 33, "Resident Evil 1 %s", who);
    if(fs_vmu_set_default_header(&s_saveHeader) < 0)
        printf("RE1 Dreamcast: could not set the save header\n");
}

// Set when X or Y is held at power-on: skip the title and character select
// and start the game at once (read by GameInit.cpp).
int g_Re1DcDirectBoot = 0;

extern int main_loop(void);
extern void Re1DcSettingsUseCard(const char *root);
extern void Re1DcSettingsLoad(void);
extern void Re1DcVmuScreenUpdate(bool movie);
extern void UpdateVideoPlayback(void);
extern void SetVideoResolution(int width, int height);
extern void setSomeColor(int r, int g, int b);
// Updates are paced by the display, not by the millisecond clock: the
// vertical-blank interrupt counts here (the port always drives a 60 Hz mode -
// VGA, or NTSC-timed interlace on other cables), and the main loop starts a
// gameplay update every second blank and a menu update every blank. Paced by
// the 33 ms clock instead, an update started anywhere between two blanks, and
// about one frame in eight stayed on screen for three blanks and the next for
// one (Flycast, the 2F corridor): judder, although every update was on time.
// The cost is the PlayStation's own rate - 29.97 updates a second where the PC
// pump's 33 ms gave 30.3.
static volatile uint32_t s_vblanks = 0;
// A menu screen that draws the game's models (Extreme Battle's PLAYER SELECT,
// Extras.cpp) asks for the game's own 30 updates a second while it is up.
volatile int g_Re1DcHalfRate = 0;
// How long each frame stayed on screen, in blanks, counted from the display's
// own frame-buffer address changing: 2 is a steady 30 frames a second, 1 or 3
// and more is judder. Totals since boot by blanks (the last bucket is 5 or
// more), for the emulator harness and the overlay.
volatile uint32_t g_Re1DcVblankGaps[6];
// The same, counted from when the current camera came up (the profile page):
// frames shown for one blank, two, and three or more.
uint32_t g_Re1DcCameraShown[3] = {};
// The game's thread and whether it is waiting in the loop below for a blank.
// A thread woken from an interrupt is only made ready: KOS switches to it at
// the next scheduler tick (THD_SCHED_HZ, every 10 ms) unless the interrupt
// asks for it at once, and with the processor idle in between, an update due
// on a blank began up to 10 ms after it - late enough that its frame missed
// its slot and stayed on screen for three blanks (a console, the 2F stairs:
// one frame in five, with no update over 29 ms). thd_schedule_next makes the
// interrupt return straight to the game.
static volatile bool s_gameWaitsForBlank = false;
static volatile uint64_t s_vblankUs = 0;    // when the last blank came
// How long after its blank each update began, from when the current camera
// came up (the profile page): under 1 ms, 1-3, 3-6 and over 6.
uint32_t g_Re1DcCameraWake[4] = {};
static void count_vblank(uint32_t, void *) {
    s_vblankUs = timer_us_gettime64();
    ++s_vblanks;
    // A scene's voice line loads with the game waiting on the disc, for longer
    // than a press lasts: the blank sees Start for SceneSkip_Frame.
    {
        static bool startWasDown = false;
        maple_device_t *pad = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
        cont_state_t *state = pad ? (cont_state_t *)maple_dev_status(pad) : nullptr;
        const bool startDown = state && (state->buttons & CONT_START);
        if(startDown && !startWasDown) g_sceneStartLatch = 1;
        startWasDown = startDown;
    }
    static uint32_t shown = 0, blanks = 0;
    const uint32_t fb = PVR_GET(PVR_FB_ADDR);
    ++blanks;
    if(fb != shown) {
        if(shown) ++g_Re1DcVblankGaps[blanks > 5 ? 5 : blanks];
        shown = fb;
        blanks = 0;
    }
    genwait_wake_all((void *)&s_vblanks);
    if(s_gameWaitsForBlank && s_gameThread) thd_schedule_next(s_gameThread);
}

int main() {
    // Keep the hardware framebuffer black while the first game assets load,
    // before the first Marni frame exists to paint over it.
    vid_clear(0, 0, 0);
    // The disc boots to the title screen. Test shortcut only: hold X (Jill) or
    // Y (Chris) during boot to start the game directly, as earlier test discs
    // always did. This is not a change to the game's own character select.
    // The program handed out to players (RE1DC_PUBLIC, build_live.sh) has
    // neither this shortcut nor the debug menu below.
    thd_sleep(100);
#ifdef RE1DC_PUBLIC
    const int character = 0;
    printf("RE1 Dreamcast: player program, developer tools left out\n");
#else
    maple_device_t *controller = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
    cont_state_t *pad = controller ? (cont_state_t *)maple_dev_status(controller)
                                   : nullptr;
    const int character = pad && (pad->buttons & CONT_X) ? 1 : 0;
    g_Re1DcDirectBoot = pad && (pad->buttons & (CONT_X | CONT_Y)) ? 1 : 0;
    printf("RE1 Dreamcast: test program, developer tools included\n");
#endif
    printf("RE1 Dreamcast boot: %s\n", !g_Re1DcDirectBoot ? "title screen"
           : character ? "direct, Jill" : "direct, Chris");
    SetAssetBase("/cd");
    SetAssetVersion("USA");
    // Saves go to the first memory card present at boot; the disc is
    // read-only. The payload is the PC save's bytes. KOS wraps every file
    // written to a card in the default header set here, so the console's
    // memory card manager shows each one as "RE1dat" with an icon and they
    // can be told apart from other games' data when deleting. Without a card
    // the save root stays on the disc and saving fails exactly as before.
    // The card in use is the one that holds the settings file: every card
    // plugged in is looked at, and the first with RE1sys.dat is taken, so
    // after the first time nothing is asked. With none (a first boot, or a
    // new card) the title asks which card to use (CardSelect.cpp) and the
    // settings file is made on it then.
    snprintf(s_noCardRoot, sizeof(s_noCardRoot), "%s", GetSaveRoot());
    card_header_setup();
    int found = -1;
    for(int slot = 0; slot < 8 && found < 0; ++slot) {
        if(!card_device(slot)) continue;
        char path[32];
        snprintf(path, sizeof(path), "/vmu/%c%d/RE1sys.dat", 'a' + slot / 2, slot % 2 + 1);
        file_t file = fs_open(path, O_RDONLY);
        if(file != FILEHND_INVALID) {
            fs_close(file);
            found = slot;
        }
    }
    if(found >= 0) {
        card_use(found);
        printf("RE1 Dreamcast: saves on %s\n", GetSaveRoot());
    } else {
        g_Re1DcCardPick = 1;
        printf("RE1 Dreamcast: no card holds the settings; the title asks for one\n");
    }
    // The F1 debug menu (room change, inventory, flag editor, quick
    // save/load) is a port-side tool that config.ini enables on PC. There is
    // no config file here, and reaching a late-game room for a hardware test
    // otherwise takes hours. It opens with both triggers + X (or F1 on a
    // keyboard). Off in the program handed out to players.
#ifdef RE1DC_PUBLIC
    g_debugFeaturesEnabled = 0;
#else
    g_debugFeaturesEnabled = 1;
#endif
    // Controls from later games: back + run quick turn, X to reload.
    g_optQuickTurn = 1;
    g_optReloadButton = 1;
    // Rank the run on the results screen (EndingScreen.cpp).
    g_optGradedResults = 1;
    // The settings file on the card, if any, over those defaults
    // (settings_kos.cpp).
    Re1DcSettingsLoad();
    g_SelectedCharactedId = character;
    g_bWindowFocused = TRUE;
    g_bWindowActive = TRUE;
    g_bQuitFlag = FALSE;

    if(snd_stream_init() < 0) plat_fatal("AICA streaming initialization failed");
    StartSoundSystemAsync(nullptr);
    TaskScheduler_Init();
    InitializeMarniSystem();
    if(!g_pMarniDirect3D || !IsGraphicsSystemReadyForOperation())
        plat_fatal("PowerVR initialization failed");
    Re1DcInstallHardwareDiagnostics();
    std::set_new_handler(Re1DcReportOutOfMemory);
    // The standalone intro text intentionally has no room backdrop. Override
    // only this test's clear colour, leaving the PC game's defaults alone.
    g_debugClearR = g_debugClearG = g_debugClearB = 0.0f;
    MarniClear();
    MarniPresent();

    // The normal PC route passes through logos_state before character select.
    // That state changes Marni's logical surface from 640x480 to 320x240 and
    // initializes the sprite tint. A direct game_start test must reproduce
    // this handoff or every room primitive is drawn at half screen size.
    SetVideoResolution(320, 240);
    setSomeColor(128, 128, 128);

    kthread_t *watchdog = thd_create(0, opening_watchdog, nullptr);
    if(!watchdog) plat_fatal("Opening watchdog thread creation failed");

    uint64_t deadline = timer_ms_gettime64();
    g_dwGameTimer1 = (DWORD)deadline;
    s_gameThread = thd_get_current();
    const bool vblankPacing = vblank_handler_add(count_vblank, nullptr) >= 0;
    uint32_t nextVblank = s_vblanks;
    uint32_t lateTicks = 0;
    uint32_t maxLateMs = 0;
    uint32_t scheduledIntervalMs = 33;
    uint32_t updates = 0;
    uint8_t previousStage = 0xff, previousRoom = 0xff;
    uint8_t roomVisits[7][32] = {};
    bool diagnosticComboWasPressed = false;
    bool waitedForBlank = false;
    while(!g_bQuitFlag) {
        if(vblankPacing) {
            if((int32_t)(s_vblanks - nextVblank) < 0) {
                // Woken by the blank; the timeout only covers a wake-up
                // that came between the test and the wait.
                s_gameWaitsForBlank = true;
                genwait_wait((void *)&s_vblanks, "re1 frame", 2);
                s_gameWaitsForBlank = false;
                waitedForBlank = true;
                continue;
            }
            deadline = timer_ms_gettime64();     // the clock pacing below is off
        }
        const uint32_t startVblank = s_vblanks;
        // Only an update that waited for its blank says how quickly the
        // game was woken; a late one starts at once, between blanks.
        const uint32_t wakeUs = waitedForBlank
            ? (uint32_t)(timer_us_gettime64() - s_vblankUs) : UINT32_MAX;
        waitedForBlank = false;
        const uint64_t now = timer_ms_gettime64();
        if(now < deadline) {
            thd_sleep(1);
            continue;
        }
        const uint32_t late = (uint32_t)(now - deadline);
        if(late > maxLateMs) maxLateMs = late;
        if(late > scheduledIntervalMs) ++lateTicks;
        // The PC pump uses 33 ms in gameplay and 16 ms when the game is
        // inactive (menus/title). It never runs a burst of old updates after
        // a slow file read. Keep that behaviour:
        // the CD stall can leave a letter on screen, but replaying overdue
        // updates then makes the remaining letters race across the screen.
        g_dwGameTimer1 = (DWORD)now;
        // Opt-in hardware overlay: both triggers + Y toggles it. Sampling
        // Maple here does not alter the game's own controller state.
        maple_device_t *currentPad = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
        cont_state_t *currentState = currentPad
            ? (cont_state_t *)maple_dev_status(currentPad) : nullptr;
        bool diagnosticCombo = currentState &&
            currentState->ltrig > 200 && currentState->rtrig > 200 &&
            (currentState->buttons & CONT_Y);
        if(diagnosticCombo && !diagnosticComboWasPressed) {
            if(!g_Re1DcShowDiagnostics) {
                g_Re1DcShowDiagnostics = true;
                g_Re1DcDiagnosticsPage = 0;
            } else if(g_Re1DcDiagnosticsPage == 0) {
                g_Re1DcDiagnosticsPage = 1;
            } else {
                g_Re1DcShowDiagnostics = false;
            }
        }
        diagnosticComboWasPressed = diagnosticCombo;
        // Both triggers + X: the debug menu's open/close toggle
        // (debug_menu_overlay does its own edge detection).
#ifndef RE1DC_PUBLIC
        g_Re1DcDebugMenuCombo = currentState &&
            currentState->ltrig > 200 && currentState->rtrig > 200 &&
            (currentState->buttons & CONT_X);
#endif
        s_updateStarted = updates + 1;
        Re1DcSampleHardwareMemory(s_updateStarted);
        uint32_t filesBefore[4] = {};
        Re1DcFileStats(filesBefore);
        memset(g_Re1DcPhaseUs, 0, sizeof(g_Re1DcPhaseUs));
        memset(g_Re1DcLogicUs, 0, sizeof(g_Re1DcLogicUs));
        memset(g_Re1DcSceneUs, 0, sizeof(g_Re1DcSceneUs));
        memset(g_Re1DcDrawUs, 0, sizeof(g_Re1DcDrawUs));
        uint32_t countersBefore[RE1DC_COUNTER_COUNT];
        for(int i = 0; i < RE1DC_COUNTER_COUNT; ++i) countersBefore[i] = g_Re1DcCounters[i];
        s_phaseLast = timer_us_gettime64();
        s_logicLast = s_phaseLast;
        // While a movie is up the loop runs the video state machine instead
        // of the game, the same gate as the PC message loops (win32/main.cpp
        // 0x00441dfe): the game freezes underneath the movie.
        bool movieUpdate = false;
        if(g_bMCINotifyEnabled) {
            if(g_bMCINotifyFlag) {
                UpdateVideoPlayback();
                movieUpdate = true;
            } else {
                g_bMCINotifyFlag = TRUE;
            }
        }
        if(!movieUpdate && main_loop() == 0) break;
        Re1DcVmuScreenUpdate(movieUpdate);
        Re1DcPhaseMark(7);
        {
            // Track the slowest update since the current camera angle came up,
            // ignoring updates that read from the disc (a room load would
            // swamp everything else). Kept per camera so a slow one can be
            // played through normally and the overlay opened afterwards -
            // still on that camera, after the fight - to read what its
            // slowest frame was made of.
            // The first updates on a camera are its setup (the background
            // unpacked, models built after a room load), not its play.
            static uint32_t worst[9] = {};
            static int profiledStage = -1, profiledRoom = -1;
            static uint32_t roomUpdates = 0;
            static uint64_t lastStart = 0;
            static uint64_t paceSum = 0;
            static uint64_t phaseSum[9] = {};
            static uint64_t logicSum[6] = {};
            static uint64_t sceneSum[8] = {};
            static uint64_t drawSum[5] = {};
            static uint64_t counterSum[RE1DC_COUNTER_COUNT] = {};
            static uint32_t phaseCount = 0;
            static int profiledCamera = -1;
            if(g_stageId != profiledStage || g_roomId != profiledRoom ||
               g_roomCameraId != profiledCamera) {
                profiledStage = g_stageId;
                profiledRoom = g_roomId;
                profiledCamera = g_roomCameraId;
                memset(worst, 0, sizeof(worst));
                memset(phaseSum, 0, sizeof(phaseSum));
                memset(logicSum, 0, sizeof(logicSum));
                memset(sceneSum, 0, sizeof(sceneSum));
                memset(drawSum, 0, sizeof(drawSum));
                memset(counterSum, 0, sizeof(counterSum));
                memset(g_Re1DcSlowCounters, 0, sizeof(g_Re1DcSlowCounters));
                memset(g_Re1DcMeanCounters, 0, sizeof(g_Re1DcMeanCounters));
                memset(g_Re1DcSlowDraw, 0, sizeof(g_Re1DcSlowDraw));
                memset(g_Re1DcMeanDraw, 0, sizeof(g_Re1DcMeanDraw));
                memset(g_Re1DcSlowScene, 0, sizeof(g_Re1DcSlowScene));
                memset(g_Re1DcMeanScene, 0, sizeof(g_Re1DcMeanScene));
                memset(g_Re1DcMeanFrame, 0, sizeof(g_Re1DcMeanFrame));
                memset(g_Re1DcSlowLogic, 0, sizeof(g_Re1DcSlowLogic));
                memset(g_Re1DcMeanLogic, 0, sizeof(g_Re1DcMeanLogic));
                phaseCount = 0;
                memset(g_Re1DcRoomPace, 0, sizeof(g_Re1DcRoomPace));
                memset(g_Re1DcCameraShown, 0, sizeof(g_Re1DcCameraShown));
                memset(g_Re1DcCameraWake, 0, sizeof(g_Re1DcCameraWake));
                roomUpdates = 0;
                paceSum = 0;
            }
            uint32_t filesAfter[4] = {};
            Re1DcFileStats(filesAfter);
            const bool readDisc = filesAfter[0] != filesBefore[0] ||
                                  filesAfter[1] != filesBefore[1];
            // The pace the game actually ran at: time from one update's
            // start to the next, waits and all - what a player sees as
            // slowdown, whatever it is made of.
            const bool settled = ++roomUpdates > 45;
            if(settled && !g_Re1DcShowDiagnostics && !readDisc && lastStart != 0) {
                const uint32_t gap = (uint32_t)(now - lastStart);
                paceSum += gap;
                ++g_Re1DcRoomPace[3];
                g_Re1DcRoomPace[0] = (uint32_t)(paceSum / g_Re1DcRoomPace[3]);
                if(gap > g_Re1DcRoomPace[1]) g_Re1DcRoomPace[1] = gap;
                if(gap > 34) ++g_Re1DcRoomPace[2];
            }
            lastStart = now;
            {
                uint32_t all = 0;
                for(int phase = 0; phase < 8; ++phase) all += g_Re1DcPhaseUs[phase];
                if(!readDisc) {
                    g_Re1DcRecentUpdateUs = g_Re1DcRecentUpdateUs - g_Re1DcRecentUpdateUs / 16 + all / 16;
                    for(int phase = 0; phase < 8; ++phase)
                        g_Re1DcRecentPhaseUs[phase] = g_Re1DcRecentPhaseUs[phase] -
                            g_Re1DcRecentPhaseUs[phase] / 16 + g_Re1DcPhaseUs[phase] / 16;
                }
            }
            // Only play counts (an update paced at two blanks, overlay
            // hidden): a menu's 60 Hz frames are one blank each by design.
            {
                static uint32_t lastGaps[6] = {};
                const bool counted = settled && g_bUseFrameSkip &&
                                     !g_Re1DcShowDiagnostics && !readDisc;
                for(int i = 1; i < 6; ++i) {
                    const uint32_t now = g_Re1DcVblankGaps[i];
                    if(counted) g_Re1DcCameraShown[i < 3 ? i - 1 : 2] += now - lastGaps[i];
                    lastGaps[i] = now;
                }
                if(counted && wakeUs != UINT32_MAX)
                    ++g_Re1DcCameraWake[wakeUs < 1000 ? 0 : wakeUs < 3000 ? 1 : wakeUs < 6000 ? 2 : 3];
            }
            uint32_t counters[RE1DC_COUNTER_COUNT];
            for(int i = 0; i < RE1DC_COUNTER_COUNT; ++i)
                counters[i] = g_Re1DcCounters[i] - countersBefore[i];
            if(settled && !g_Re1DcShowDiagnostics && !readDisc) {
                uint32_t total = 0;
                for(int phase = 0; phase < 8; ++phase)
                    total += g_Re1DcPhaseUs[phase];
                if(total > worst[8]) {
                    memcpy(worst, g_Re1DcPhaseUs, sizeof(g_Re1DcPhaseUs));
                    worst[8] = total;
                    memcpy(g_Re1DcSlowLogic, g_Re1DcLogicUs, sizeof(g_Re1DcSlowLogic));
                    memcpy(g_Re1DcSlowScene, g_Re1DcSceneUs, sizeof(g_Re1DcSlowScene));
                    memcpy(g_Re1DcSlowDraw, g_Re1DcDrawUs, sizeof(g_Re1DcSlowDraw));
                    memcpy(g_Re1DcSlowCounters, counters, sizeof(g_Re1DcSlowCounters));
                }
                // The typical update as well as the worst: a camera change
                // is one long update, steady slowdown is every update.
                for(int phase = 0; phase < 8; ++phase) phaseSum[phase] += g_Re1DcPhaseUs[phase];
                phaseSum[8] += total;
                ++phaseCount;
                for(int phase = 0; phase < 9; ++phase)
                    g_Re1DcMeanFrame[phase] = (uint32_t)(phaseSum[phase] / phaseCount);
                for(int part = 0; part < 6; ++part) {
                    logicSum[part] += g_Re1DcLogicUs[part];
                    g_Re1DcMeanLogic[part] = (uint32_t)(logicSum[part] / phaseCount);
                }
                for(int part = 0; part < 8; ++part) {
                    sceneSum[part] += g_Re1DcSceneUs[part];
                    g_Re1DcMeanScene[part] = (uint32_t)(sceneSum[part] / phaseCount);
                }
                for(int part = 0; part < 5; ++part) {
                    drawSum[part] += g_Re1DcDrawUs[part];
                    g_Re1DcMeanDraw[part] = (uint32_t)(drawSum[part] / phaseCount);
                }
                for(int i = 0; i < RE1DC_COUNTER_COUNT; ++i) {
                    counterSum[i] += counters[i];
                    g_Re1DcMeanCounters[i] = (uint32_t)(counterSum[i] / phaseCount);
                }
                memcpy(g_Re1DcSlowFrame, worst, sizeof(g_Re1DcSlowFrame));
            }
        }
        // The PC pump (win32/main.cpp, 0x00441f14) tests g_bUseFrameSkip,
        // which SetFrameRateMode latched from g_bGameActive at the START of
        // the main_loop that just ran. Read the same latch rather than
        // g_bGameActive itself: a menu or door that changes the flag inside
        // main_loop then switches pace one update later, exactly as on PC.
        scheduledIntervalMs = (g_bUseFrameSkip || g_Re1DcHalfRate) ? 33 : 16;
        deadline += scheduledIntervalMs;
        ++updates;
        s_updateFinished = updates;
        const uint64_t completed = timer_ms_gettime64();
        g_Re1DcLastUpdateMs = (uint32_t)(completed - now);
        const bool newRoom = g_RdtPointer &&
            (g_stageId != previousStage || g_roomId != previousRoom);
        if(newRoom) {
            previousStage = g_stageId;
            previousRoom = g_roomId;
            ++g_Re1DcRoomsEntered;
            if(g_stageId < 7 && g_roomId < 32)
                g_Re1DcCurrentRoomVisit = ++roomVisits[g_stageId][g_roomId];
            else g_Re1DcCurrentRoomVisit = 0;
        }
        if(newRoom || (updates % 30) == 0) {
            Re1DcTextureStats(g_Re1DcTextureSnapshot);
            Re1DcTextureFootprint(g_Re1DcFootprintSnapshot);
        }
        if(newRoom) {
            uint32_t budget[6] = {};
            Re1DcSampleHeapAtRoomChange();
            Re1DcRenderBudgetStats(budget);
            printf("RE1 memory: heap free=%lu largest block=%lu | "
                   "TA frame peak=%lu/%lu bytes (budgeted %lu) "
                   "refused triangles=%lu | VRAM saved by trimming=%lu "
                   "(palette-half fallbacks=%lu) | disc-streamed sounds=%lu "
                   "underrun frames=%lu\n",
                   (unsigned long)g_Re1DcHeapFree,
                   (unsigned long)g_Re1DcHeapLargest,
                   (unsigned long)budget[0], (unsigned long)budget[1],
                   (unsigned long)budget[2], (unsigned long)budget[3],
                   (unsigned long)Re1DcTrimmedTextureBytes(),
                   (unsigned long)Re1DcTextureRegionFallbacks(),
                   (unsigned long)Re1DcAudioStreamedBanks(),
                   (unsigned long)Re1DcAudioStreamUnderrunFrames());
            uint32_t file[4] = {};
            unsigned int effects[7] = {}, masks[4] = {};
            unsigned int spawn[5] = {};
            unsigned int cache[2] = {};
            Re1DcFileStats(file);
            EffectRenderStatsForDiagnostics(effects);
            EffectSpawnStatsForDiagnostics(spawn);
            TextureCLUTCacheStatsForDiagnostics(cache);
            RoomMaskStatsForDiagnostics(masks);
            printf("RE1 room visit: stage=%u room=%u visit=%lu transitions=%lu "
                   "VRAM free=%lu live=%lu/%lu page=%lu/%lu retired=%lu/%lu "
                   "created=%lu released=%lu peak=%lu cache=%u/%u "
                   "texture fails=%lu file fails=%lu effect upload fails=%u "
                   "effect missing=%u/%u mask missing=%u/%u spawn=%u/%u/%u/%u/%u\n",
                   (unsigned)g_stageId, (unsigned)g_roomId,
                   (unsigned long)g_Re1DcCurrentRoomVisit,
                   (unsigned long)g_Re1DcRoomsEntered,
                   (unsigned long)g_Re1DcTextureSnapshot[6],
                   (unsigned long)g_Re1DcTextureSnapshot[0],
                   (unsigned long)g_Re1DcTextureSnapshot[1],
                   (unsigned long)g_Re1DcTextureSnapshot[2],
                   (unsigned long)g_Re1DcTextureSnapshot[3],
                   (unsigned long)g_Re1DcTextureSnapshot[4],
                   (unsigned long)g_Re1DcTextureSnapshot[5],
                   (unsigned long)g_Re1DcTextureSnapshot[7],
                   (unsigned long)g_Re1DcTextureSnapshot[8],
                   (unsigned long)g_Re1DcTextureSnapshot[10],
                   cache[0], cache[1],
                   (unsigned long)g_Re1DcTextureFailCount,
                   (unsigned long)file[1],
                   EffectPageUploadFailuresForDiagnostics(),
                   effects[1], effects[2], masks[1], masks[2],
                   spawn[0], spawn[4], spawn[1], spawn[2], spawn[3]);
            printf("RE1 texture budget: logical=%lu pad=%lu background=%lu "
                   "other=%lu/%lu bytes fail slots/space/allocator/convert="
                   "%lu/%lu/%lu/%lu\n",
                   (unsigned long)g_Re1DcFootprintSnapshot[0],
                   (unsigned long)g_Re1DcFootprintSnapshot[1],
                   (unsigned long)g_Re1DcFootprintSnapshot[2],
                   (unsigned long)g_Re1DcFootprintSnapshot[3],
                   (unsigned long)g_Re1DcFootprintSnapshot[4],
                   (unsigned long)g_Re1DcTextureSnapshot[11],
                   (unsigned long)g_Re1DcTextureSnapshot[12],
                   (unsigned long)g_Re1DcTextureSnapshot[13],
                   (unsigned long)g_Re1DcTextureSnapshot[14]);
        }
        if(vblankPacing) {
            // The next update is due this many blanks after this one began;
            // if that has already passed it starts at once - no skipped
            // logic, no fast-forward burst, as with the clock below.
            nextVblank = startVblank + ((g_bUseFrameSkip || g_Re1DcHalfRate) ? 2u : 1u);
            if((int32_t)(s_vblanks - nextVblank) > 0) {
                ++lateTicks;
                nextVblank = s_vblanks;
            }
        } else if(completed > deadline) {
            const uint32_t overrun = (uint32_t)(completed - deadline);
            if(overrun > maxLateMs) maxLateMs = overrun;
            ++lateTicks;
            deadline = completed; // no skipped logic, no fast-forward burst
        }
        if((updates % 150) == 0) {
            uint32_t pvrWaitMs = 0, pvrSubmitMs = 0, listCalls[3] = {};
            Re1DcLastPvrTimings(&pvrWaitMs, &pvrSubmitMs, listCalls);
            const ScdEventEntry &event = g_ScdEventTable[0];
            unsigned int activeEvents = 0;
            for(unsigned int i = 0; i < 8; ++i)
                if(g_ScdEventTable[i].active) activeEvents |= 1u << i;
            const unsigned int eventOffset = g_RdtPointer && event.scriptPtr
                ? (unsigned int)((uintptr_t)event.scriptPtr -
                                 (uintptr_t)g_RdtPointer) : 0;
            printf("RE1 live: tick=%lu room=%u/%u cam=%u player=%u "
                   "pos=%d,%d anim=%u/%u msg=%u/%u voice=%u "
                   "events=%02x event0=%u/%u/%u screen=%08lx tint=%d,%d,%d "
                   "audio=%lu "
                   "late=%lu worst=%lu ms\n",
                   (unsigned long)updates, (unsigned)g_stageId,
                   (unsigned)g_roomId, (unsigned)g_roomCameraId,
                   (unsigned)g_playerEntity.id,
                   (int)g_playerEntity.scaMatrixData.localMatrix.t[0],
                   (int)g_playerEntity.scaMatrixData.localMatrix.t[2],
                   (unsigned)g_playerEntity.animationId,
                   (unsigned)g_playerEntity.animation_frame_id,
                   (unsigned)g_MessageStateCounter,
                   (unsigned)g_MessageCharTimer,
                   (unsigned)((g_main_state_flags & MSF_VOICE_PLAYING) != 0),
                   activeEvents,
                   (unsigned)event.active, (unsigned)event.state,
                   eventOffset,
                   (unsigned long)g_main_state_flags,
                   g_spriteAnimR, g_spriteAnimG, g_spriteAnimB,
                   (unsigned long)(completed - now),
                   (unsigned long)lateTicks, (unsigned long)maxLateMs);
            printf("RE1 render: PVR wait=%lu submit=%lu ms "
                   "OP=%lu TR=%lu PT=%lu\n",
                   (unsigned long)pvrWaitMs, (unsigned long)pvrSubmitMs,
                   (unsigned long)listCalls[0], (unsigned long)listCalls[1],
                   (unsigned long)listCalls[2]);
        }
    }
    printf("RE1 live opening end: %lu late updates, worst %lu ms\n",
           (unsigned long)lateTicks, (unsigned long)maxLateMs);
    CleanupSoundManagerResources();
    return 0;
}
