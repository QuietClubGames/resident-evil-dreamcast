// FileLoader.cpp - Asset file loading implementation
// Original function: LoadFile at 0x00411e10 (Ghidra)
// Handles fopen/fread with retry logic and path resolution
#include "../Globals.h"
#include "../platform/platform.h"
#include "../system/AssetPath.h"
#include "FileLoader.h"
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#ifdef RE1DC_DIRECT_OPENING_TEST
static uint32_t s_fileStats[4] = {}; // successful, failed, last ms, worst ms
void Re1DcFileStats(uint32_t out[4]) {
    if (out) for (int i = 0; i < 4; ++i) out[i] = s_fileStats[i];
}
// The furthest into g_DataBuffer any file has reached, in bytes: rooms,
// models and sounds are read into it one after another.
static uint32_t s_dataBufferPeak = 0;
uint32_t Re1DcDataBufferPeak(void) { return s_dataBufferPeak; }

// ============================================================================
// Arrange mode's files - port addition, no original address.
//
// dreamcast/tools/dc/arrange.py makes the Director's Cut's Arrange rooms in
// the PC's formats under arrange/ on the disc, with the PC's own names (the
// room file, its backgrounds stageN/rcNNNc.pak and its mask pictures
// objspr/osp0SRRC.pak), and lists them in arrange/files.txt (a line
// "name>other" reads `name` from `other` below the data root; a room file
// read from a .rdp is rebuilt from the PC's, ArrangeRebuild). While
// g_arrangeMode is set, a file the list names is read from there instead.
// ============================================================================
#define ARRANGE_LIST_BYTES 32768
static char s_arrangeList[ARRANGE_LIST_BYTES];

static void arrange_relative(const char* path, char* out, size_t size)
{
    // The game's paths: GAME_DATA_ROOT, then the file below it.
    const char* rel = path;
    if (strncmp(path, GAME_DATA_ROOT, GAME_DATA_ROOT_LEN) == 0) rel = path + GAME_DATA_ROOT_LEN;
    size_t n = 0;
    for (; rel[0] != 0 && n + 1 < size; rel++) {
        char c = rel[0];
        if (c == '\\') c = '/';
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        out[n++] = c;
    }
    out[n] = 0;
}

static bool ArrangeRedirect(const char* path, char* out, size_t size);

// arrange/sounds.txt (dreamcast/tools/dc/arrange_sounds.py): the enemy sounds
// an Arrange room needs in place of its PC room's, and room sounds its scripts
// play that the PC room has none for (room 101's and 718's window glass) - lines of
// "INDEX PLAYER SLOT NAME", INDEX being g_RoomSoundNameTable's. The Battle
// Game's rooms have their own list, battle/sounds.txt (saturn/battle.py).
#define ARRANGE_SOUNDS_BYTES 8192
static char s_arrangeSounds[ARRANGE_SOUNDS_BYTES];
static int  s_arrangeSoundsState = 0;  // 0 not read, 1 read, -1 none on the disc
static int  s_arrangeSoundsMode = 0;   // the list read: 1 Arrange's, 2 the Battle Game's

// The sound Arrange mode (or the Battle Game) plays from slot `slot` of table
// row `index` for room file variant `player`, written into `out`; false to
// keep the PC's.
bool Re1DcArrangeSound(int index, int player, int slot, char* out, size_t size)
{
    const int mode = g_battleMode != 0 ? 2 : (g_arrangeMode != 0 ? 1 : 0);
    if (mode == 0) return false;
    if (s_arrangeSoundsMode != mode) {
        s_arrangeSoundsMode = mode;
        s_arrangeSoundsState = 0;
    }
    if (s_arrangeSoundsState == 0) {
        char resolved[260];
        char normalized[260];
        const char* listPath = ResolveAssetRoot(mode == 2 ? GAME_DATA_ROOT "battle\\sounds.txt"
                                                          : GAME_DATA_ROOT "arrange\\sounds.txt",
                                                resolved, sizeof(resolved));
        listPath = plat_normalize_path(listPath, normalized, sizeof(normalized));
        const size_t read = plat_file_read_into(listPath, s_arrangeSounds, ARRANGE_SOUNDS_BYTES - 1);
        if (read == (size_t)-1 || read == 0) {
            s_arrangeSoundsState = -1;
        } else {
            s_arrangeSounds[read] = 0;
            s_arrangeSoundsState = 1;
        }
    }
    if (s_arrangeSoundsState != 1) return false;
    for (const char* line = s_arrangeSounds; *line != 0;) {
        // Most lines are other rooms': look at the index before the rest.
        if (atoi(line) == index) {
            int lineIndex = 0, linePlayer = 0, lineSlot = 0;
            char name[32];
            if (sscanf(line, "%d %d %d %31s", &lineIndex, &linePlayer, &lineSlot, name) == 4 &&
                linePlayer == player && lineSlot == slot) {
                snprintf(out, size, "%s", name);
                return true;
            }
        }
        const char* end = strchr(line, '\n');
        if (end == NULL) break;
        line = end + 1;
    }
    return false;
}

// Does Arrange mode have its own copy of the file at `path`?
bool Re1DcArrangeHas(const char* path)
{
    char out[260];
    return ArrangeRedirect(path, out, sizeof(out));
}

// A file list (arrange/files.txt, battle/files.txt): read once, then each
// path looked up in it. A line names a file below the data root that is read
// from `folder` instead; "name>other" reads `name` from `other`, below the
// data root.
struct FileList {
    const char* listPath;   // below the data root
    const char* folder;     // where its files are, below the data root
    char*       text;
    size_t      bytes;
    int         state;      // 0 not read, 1 read, -1 none on the disc
};

static bool list_redirect(FileList& list, const char* path, char* out, size_t size)
{
    if (list.state == 0) {
        char listName[64];
        char resolved[260];
        char normalized[260];
        snprintf(listName, sizeof(listName), "%s%s", GAME_DATA_ROOT, list.listPath);
        const char* listPath = ResolveAssetRoot(listName, resolved, sizeof(resolved));
        listPath = plat_normalize_path(listPath, normalized, sizeof(normalized));
        const size_t read = plat_file_read_into(listPath, list.text, list.bytes - 1);
        if (read == (size_t)-1 || read == 0) {
            list.state = -1;
        } else {
            list.text[read] = 0;
            list.state = 1;
        }
    }
    if (list.state != 1) return false;
    char rel[128];
    arrange_relative(path, rel, sizeof(rel));
    const size_t length = strlen(rel);
    if (length == 0) return false;
    for (const char* line = list.text; *line != 0;) {
        const char* end = strchr(line, '\n');
        const size_t lineLength = end ? (size_t)(end - line) : strlen(line);
        // "name>other": the Director's Cut has one room file for both
        // characters where the PC has a Jill one, and Arrange plays the
        // shared one.
        const char* alias = (const char*)memchr(line, '>', lineLength);
        const size_t nameLength = alias ? (size_t)(alias - line) : lineLength;
        if (nameLength == length && strncmp(line, rel, length) == 0) {
            if (alias != NULL) {
                snprintf(out, size, "%s%.*s", GAME_DATA_ROOT,
                         (int)(lineLength - nameLength - 1), alias + 1);
            } else {
                snprintf(out, size, "%s%s\\%s", GAME_DATA_ROOT, list.folder, rel);
            }
            return true;
        }
        if (end == NULL) break;
        line = end + 1;
    }
    return false;
}

static FileList s_arrangeFiles = { "arrange\\files.txt", "arrange", s_arrangeList, ARRANGE_LIST_BYTES, 0 };

// REBIRTH MODE (g_arrangeMode 2) shows eighteen of Arrange's rooms through the
// ORIGINAL cameras, as Deadly Silence does: its rooms are the Director's Cut's
// normal rooms, and only seven rooms of its Rebirth have Arrange's cameras
// (dreamcast/tools/ds/rebirth_views.py, which found them by comparing the
// DS's room files with the PC's). rebirth/views.txt names those rooms' files
// in arrange/files.txt's form and is looked in first: a room file read from
// the Director's Cut's normal room (rebirth/stageN/roomNRRP.rdp, rebuilt from
// the PC's like Arrange's), or "name>=" for the game's own file - the PC's
// room, its pictures and its mask pictures.
#define REBIRTH_VIEWS_BYTES 4096
static char s_rebirthViews[REBIRTH_VIEWS_BYTES];
static FileList s_rebirthViewFiles = { "rebirth\\views.txt", "rebirth", s_rebirthViews, REBIRTH_VIEWS_BYTES, 0 };

static bool ArrangeRedirect(const char* path, char* out, size_t size)
{
    if (g_arrangeMode == 0) return false;
    if (g_arrangeMode == 2 && list_redirect(s_rebirthViewFiles, path, out, size)) {
        const size_t n = strlen(out);
        return !(n > 0 && out[n - 1] == '=');       // "=": the game's own
    }
    return list_redirect(s_arrangeFiles, path, out, size);
}

// The Battle Game's files - port addition, no original address.
// dreamcast/tools/saturn/battle.py writes the Saturn's own backgrounds and
// mask pictures for the battle rooms whose pictures are not the PC's (the
// Tyrant's lab, with its smashed tubes) under battle/ with the PC's names,
// and lists them in battle/files.txt. While the Battle Game is played, a
// file the list names is read from there instead.
#define BATTLE_LIST_BYTES 2048
static char s_battleList[BATTLE_LIST_BYTES];
static FileList s_battleFiles = { "battle\\files.txt", "battle", s_battleList, BATTLE_LIST_BYTES, 0 };

static bool BattleRedirect(const char* path, char* out, size_t size)
{
    if (g_battleMode == 0) return false;
    return list_redirect(s_battleFiles, path, out, size);
}

// An Arrange room file kept as its differences from the PC's room of the same
// name (arrange/stageN/roomNRRP.rdp, made by arrange.py's make_patch): a
// 48-byte header - "RDP1", the room file's size and FNV-1a hash, the PC
// file's size and its name below the data root (32 bytes) - then pieces: a
// word n, with its top bit set n & 0x7FFFFFFF bytes from the PC's file at
// the offset in the next word, else n bytes that follow, padded to a word.
// LoadFile has read it into `buffer`; the room is built in the same buffer,
// so the patch moves to its far end first (the converter makes sure both
// fit). Returns the room file's size, or (size_t)-1.
static uint32_t rdp_word(const unsigned char* p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static size_t ArrangeRebuild(const char* patchPath, void* buffer, size_t patchSize, size_t capacity)
{
    unsigned char* out = (unsigned char*)buffer;
    if (patchSize < 48 || memcmp(out, "RDP1", 4) != 0) return (size_t)-1;
    const uint32_t size = rdp_word(out + 4);
    const uint32_t hash = rdp_word(out + 8);
    const uint32_t baseSize = rdp_word(out + 12);
    char baseName[33];
    memcpy(baseName, out + 16, 32);
    baseName[32] = 0;
    if (capacity == (size_t)-1 || size > capacity || patchSize > capacity - size) {
        printf("RE1 load: %s does not fit its buffer\n", patchPath);
        return (size_t)-1;
    }
    unsigned char* patch = out + capacity - patchSize;
    memmove(patch, out, patchSize);

    char basePath[260];
    char resolved[260];
    snprintf(basePath, sizeof(basePath), "%s%s", GAME_DATA_ROOT, baseName);
    size_t actualBase = 0;
    const int base = plat_file_open_read(ResolveAssetRoot(basePath, resolved, sizeof(resolved)), &actualBase);
    if (base < 0 || actualBase != baseSize) {
        printf("RE1 load: %s needs %s of %lu bytes\n", patchPath, baseName, (unsigned long)baseSize);
        if (base >= 0) plat_file_close(base);
        return (size_t)-1;
    }
    size_t done = 0;
    size_t at = 48;
    bool ok = true;
    while (ok && done < size && at + 4 <= patchSize) {
        const uint32_t n = rdp_word(patch + at);
        const uint32_t length = n & 0x7FFFFFFFu;
        if (length > size - done) { ok = false; break; }
        if (n & 0x80000000u) {
            if (at + 8 > patchSize) { ok = false; break; }
            const uint32_t from = rdp_word(patch + at + 4);
            ok = from <= baseSize && length <= baseSize - from &&
                 plat_file_read_at(base, from, out + done, length);
            at += 8;
        } else {
            if (length > patchSize - at - 4) { ok = false; break; }
            memcpy(out + done, patch + at + 4, length);
            at += 4 + ((length + 3) & ~3u);
        }
        done += length;
    }
    plat_file_close(base);
    uint32_t check = 0x811C9DC5u;
    for (size_t i = 0; ok && i < done; i++) check = (check ^ out[i]) * 0x01000193u;
    if (!ok || done != size || check != hash) {
        printf("RE1 load: %s did not rebuild from %s\n", patchPath, baseName);
        return (size_t)-1;
    }
    return size;
}

static bool is_arrange_patch(const char* path)
{
    const size_t length = strlen(path);
    if (length < 4 || path[length - 4] != '.') return false;
    const char* ext = path + length - 3;
    return (ext[0] | 0x20) == 'r' && (ext[1] | 0x20) == 'd' && (ext[2] | 0x20) == 'p';
}
#endif

// ============================================================================
// LoadFile - Load a game asset file into memory (0x00411e10)
//
// The original function has retry logic:
//   1. If flag bit 5 is set: prepend install directory to path (skipped in dev)
//   2. Try fopen(path, "rb")
//   3. If fails, retry up to 2 more times (sprite buffer flag / Task_sleep)
//   4. On success: fseek to end, ftell for size, fseek back, fread into buffer
//   5. On failure after retries: show error message, return -1
// ============================================================================
size_t LoadFile(const char* path, void* buffer, unsigned char flags)
{
#ifdef RE1DC_DIRECT_OPENING_TEST
    // The crash screen names the file (Globals.h): its last 47 characters.
    if (path != NULL) {
        size_t n = strlen(path);
        const char* tail = n > sizeof(g_Re1DcLastFile) - 1 ? path + n - (sizeof(g_Re1DcLastFile) - 1) : path;
        strcpy(g_Re1DcLastFile, tail);
        g_Re1DcDoing = "LOADING A FILE";
        g_Re1DcDoingWhich = g_Re1DcLastFile;
    }
#endif
    // Paths arrive already rooted at GAME_DATA_ROOT (see system/AssetPath.h).
    // ResolveAssetRoot remaps that compile-time root to the config-selected one
    // (config.ini [Assets] Version), a no-op unless the JPN tree is active.
    char resolved[260];
#ifdef RE1DC_DIRECT_OPENING_TEST
    char arranged[260];
    if (BattleRedirect(path, arranged, sizeof(arranged)) ||
        ArrangeRedirect(path, arranged, sizeof(arranged))) path = arranged;
#endif
    const char* filePath = ResolveAssetRoot(path, resolved, sizeof(resolved));

    // Platform path fix-up: separator conversion and, on a case-sensitive
    // filesystem, case-insensitive component matching (docs/LINUX_PORT.md).
    char normalized[260];
    filePath = plat_normalize_path(filePath, normalized, sizeof(normalized));

    // Original: if (DAT_004b3998 & flags) prepend the registry install
    // directory for flagged loads. The port's GAME_DATA_ROOT (system/AssetPath.h)
    // already yields a valid working-directory-relative path in both build
    // configs, and a standalone run has no registry install entry - prepending
    // an empty one while skipping the first 8 characters truncated every
    // 0x20-flagged path ("ta\staitem.tim") and black-screened the Release
    // title flow. The flag is therefore accepted and ignored here.
    (void)flags;

    int retryCount = 0;
    BOOL showError = FALSE;
#ifdef RE1DC_DIRECT_OPENING_TEST
    const DWORD loadStarted = plat_time_ms();
#endif

    do {
#ifdef RE1DC_DIRECT_OPENING_TEST
        // Keep the original game's destination buffer and logical byte count,
        // but let the Dreamcast platform layer select a safe disc-read path.
        // The installed KOS ISO DMA streamer can leave the final partial CD
        // sector queued and hang real hardware when the handle is closed.
        // The map and inventory both stage files inside this shared buffer.
        // Bound those known destinations before the platform reads any bytes.
        size_t capacity = (size_t)-1;
        if (buffer == (void*)g_TimImageBuffer)
            capacity = sizeof(g_TimImageBuffer);
        else if (buffer == (void*)g_TimImageBuffer__bitmap)
            capacity = sizeof(g_TimImageBuffer) - 20;
        else if (buffer == (void*)(g_TimImageBuffer__bitmap + 0x10000))
            capacity = sizeof(g_TimImageBuffer) - 20 - 0x10000;
        else {
            const uintptr_t address = (uintptr_t)buffer;
            const uintptr_t mask = (uintptr_t)g_bgMaskDataBuffer;
            const uintptr_t cache = (uintptr_t)g_bgCacheBuffer;
            const uintptr_t pak = (uintptr_t)g_bgPakLoadBuffer;
            const uintptr_t data = (uintptr_t)g_DataBuffer;
            if (address >= data && address < data + sizeof(g_DataBuffer))
                capacity = data + sizeof(g_DataBuffer) - address;
            else if (address >= mask && address < mask + sizeof(g_bgMaskDataBuffer))
                capacity = mask + sizeof(g_bgMaskDataBuffer) - address;
            else if (address >= cache && address < cache + sizeof(g_bgCacheBuffer))
                capacity = cache + sizeof(g_bgCacheBuffer) - address;
            else if (address >= pak && address < pak + sizeof(g_bgPakLoadBuffer))
                capacity = pak + sizeof(g_bgPakLoadBuffer) - address;
            else if (Knife_ModelBufferRoom(buffer) != 0)
                capacity = Knife_ModelBufferRoom(buffer);
        }
        size_t fileSize = plat_file_read_into(filePath, buffer, capacity);
        if (fileSize != (size_t)-1 && is_arrange_patch(filePath))
            fileSize = ArrangeRebuild(filePath, buffer, fileSize, capacity);
        if (fileSize != (size_t)-1) {
            const uintptr_t at = (uintptr_t)buffer - (uintptr_t)g_DataBuffer;
            if (at < sizeof(g_DataBuffer) && at + fileSize > s_dataBufferPeak)
                s_dataBufferPeak = (uint32_t)(at + fileSize);
            const DWORD loadMs = plat_time_ms() - loadStarted;
            ++s_fileStats[0];
            s_fileStats[2] = loadMs;
            if (loadMs > s_fileStats[3]) s_fileStats[3] = loadMs;
            return fileSize;
        }
#else
        // Try to open the file
        FILE* fp = fopen(filePath, "rb");
        if (fp != NULL) {
            // Get file size
            fseek(fp, 0, SEEK_END);
            size_t fileSize = ftell(fp);
            fseek(fp, 0, SEEK_SET);

            // Read into buffer
            size_t bytesRead = fread(buffer, 1, fileSize, fp);
            fclose(fp);

            if (bytesRead == fileSize) {
                return fileSize;
            }

            // Partial read - treat as failure
            return (size_t)-1;
        }
#endif

        // File open failed
        if (showError) {
#ifdef RE1DC_DIRECT_OPENING_TEST
            ++s_fileStats[1];
            s_fileStats[2] = plat_time_ms() - loadStarted;
            if (s_fileStats[2] > s_fileStats[3]) s_fileStats[3] = s_fileStats[2];
            printf("RE1 load: missing %s\n", filePath);
#endif
            // Original: sprintf + display error message
            char errorMsg[256];
            sprintf(errorMsg, "Could not open file: %s", filePath + 2);
            // Original calls FUN_00497e90() which shows a dialog
            // In dev mode, just OutputDebugString for simplicity
            OutputDebugStringA("[LOAD] FAILED: ");
            OutputDebugStringA(filePath);
            OutputDebugStringA("\n");
            return (size_t)-1;
        }

        // Retry: the original sets some global flag and tries again
        // DAT_004d4690 = 0xFF - some retry indicator
        showError = TRUE;
        retryCount++;

    } while (retryCount < 2);

    return (size_t)-1;
}

#ifdef RE1DC_DIRECT_OPENING_TEST
// Port helper: the original LoadFile has no destination-capacity argument.
// Use the same root resolution, two attempts and statistics, but never let a
// .dor larger than its fixed staging buffer overwrite neighbouring RAM.
size_t LoadFileBounded(const char* path, void* buffer, size_t capacity)
{
    char resolved[260];
#ifdef RE1DC_DIRECT_OPENING_TEST
    char arranged[260];
    if (BattleRedirect(path, arranged, sizeof(arranged)) ||
        ArrangeRedirect(path, arranged, sizeof(arranged))) path = arranged;
#endif
    const char* filePath = ResolveAssetRoot(path, resolved, sizeof(resolved));
    const DWORD started = plat_time_ms();
    size_t fileSize = (size_t)-1;
    if (buffer && capacity) {
        for (int attempt = 0; attempt < 2; ++attempt) {
            fileSize = plat_file_read_into(filePath, buffer, capacity);
            if (fileSize != (size_t)-1) break;
        }
    }
    const DWORD loadMs = plat_time_ms() - started;
    s_fileStats[2] = loadMs;
    if (loadMs > s_fileStats[3]) s_fileStats[3] = loadMs;
    if (fileSize == (size_t)-1) {
        ++s_fileStats[1];
        printf("RE1 load: bounded read failed %s (capacity %lu)\n",
               filePath, (unsigned long)capacity);
    } else {
        ++s_fileStats[0];
    }
    return fileSize;
}
#endif

// ============================================================================
// LZW Decompression (unpack_pakfile_ at 0x00425ab0)
// Helper functions and main decompression routine for PAK files.
// ============================================================================

// FUN_00425a70 - Reset LZW decompression dictionary
static void pak_decomp_reset(void)
{
    // 0x00425a70-0x00425a5e: set field +0 of every 12-byte record to -1. Note
    // this clears the record's UNUSED word, not the prefix — the decoder never
    // reads it, so the reset is effectively vestigial. Reproduced as-is.
    for (int i = 0; i < PAK_DICT_ENTRIES; i++) {
        g_pakDict[i].unused = -1;
    }
    g_pakDecompNextCode = 0x103;
    g_pakDecompCodeSize = 9;
    g_pakDecompMaxCode = 0x1ff;   // 0x00425a68: _DAT_00d2b0a0
}

// FUN_00425a00 - Read a code of 'codeSize' bits from the input bitstream
static unsigned int pak_decomp_read_code(void* src, unsigned int codeSize)
{
    unsigned int result = 0;
    unsigned int bit = 1 << (codeSize - 1);

    while (bit != 0) {
        // 0x00425a10: Refill bit buffer when empty
        if (g_pakDecompBitMask == 0x80) {
            g_pakDecompCurByte = ((unsigned char*)src)[g_pakDecompInputPos];
            g_pakDecompInputPos++;
        }
        // 0x00425a30: Test current bit
        if ((g_pakDecompCurByte & g_pakDecompBitMask) != 0) {
            result |= bit;
        }
        // 0x00425a48: Advance to next bit
        g_pakDecompBitMask >>= 1;
        bit >>= 1;
        if (g_pakDecompBitMask == 0) {
            g_pakDecompBitMask = 0x80;
        }
    }
    return result;
}

// FUN_00425bc0 - Decode a string from the LZW dictionary into g_pakStringBuf
// Returns the count of characters written (starting from param_1)
static int pak_decomp_decode_string(int startPos, unsigned int code)
{
    if (code > 0xFF) {
        // Multi-character: walk the prefix chain, emitting characters in reverse
        int pos = startPos;
        do {
            unsigned int idx = code;
            code = (unsigned int)g_pakDict[idx].prefix;
            g_pakStringBuf[pos] = g_pakDict[idx].ch;
            pos++;
        } while (code > 0xFF);
        g_pakStringBuf[pos] = (char)code;
        return pos + 1;
    }
    // Single character
    g_pakStringBuf[startPos] = (char)code;
    return startPos + 1;
}

#ifdef RE1DC_DIRECT_OPENING_TEST
// The Dreamcast's unpacker: the original's output byte for byte (checked
// against the routine below on every .pak of the PC game and of the port's
// own files, 1,312 of them), at about a third of the cost. A camera cut
// unpacks the camera's background (Room.cpp load_room_bg_image) and the
// original's way - a bit at a time through globals, each string walked
// backwards into g_pakStringBuf and copied out - took ~85 ms of the cut in
// the emulator. Here the codes come off a bit buffer and each string is
// written straight into place from its end: a dictionary entry keeps its
// length (in the record's unused word, which the original never reads).
int unpack_pakfile_(void* src, void* dst)
{
    const unsigned char* in = (const unsigned char*)src;
    unsigned char* out = (unsigned char*)dst;
    PakDictEntry* const dict = g_pakDict;
    int outPos = 0;
    unsigned int inPos = 0, acc = 0, have = 0;
#define PAK_READ(code, size) do { \
        while (have < (size)) { acc = (acc << 8) | in[inPos++]; have += 8; } \
        have -= (size); (code) = (acc >> have) & ((1u << (size)) - 1); acc &= (1u << have) - 1; } while (0)
    for (;;) {
        unsigned int next = 0x103, size = 9, cur;       // the dictionary reset
        PAK_READ(cur, size);
        if (cur == 0x100) return outPos;
        out[outPos++] = (unsigned char)cur;
        unsigned int prev = cur;
        unsigned char prevFirst = (unsigned char)cur;
        for (;;) {
            PAK_READ(cur, size);
            if (cur == 0x100) return outPos;            // end of data
            if (cur == 0x102) break;                    // reset
            if (cur == 0x101) { size++; continue; }     // wider codes
            const bool special = next <= cur;           // KwKwK: the previous string + its first character
            unsigned int code = special ? prev : cur;
            const int len = code > 0xFF ? dict[code].unused : 1;
            unsigned char* p = out + outPos + len - 1;
            while (code > 0xFF) { *p-- = (unsigned char)dict[code].ch; code = (unsigned int)dict[code].prefix; }
            *p = (unsigned char)code;
            const unsigned char first = out[outPos];
            outPos += len;
            if (special) out[outPos++] = prevFirst;
            prevFirst = first;
            dict[next].prefix = (int)prev;
            dict[next].ch = (char)first;
            dict[next].unused = (prev > 0xFF ? dict[prev].unused : 1) + 1;
            next++;
            prev = cur;
        }
    }
#undef PAK_READ
}
#else
// unpack_pakfile_ (0x00425ab0) - LZW decompression of a PAK file
// src: pointer to compressed PAK data
// dst: pointer to output buffer for decompressed data
// Returns: number of bytes written to dst
int unpack_pakfile_(void* src, void* dst)
{
    int outPos = 0;
    g_pakDecompInputPos = 0;
    g_pakDecompBitMask = 0x80;
    g_pakDecompCurByte = 0;

    do {
        // 0x00425abf: Reset dictionary
        pak_decomp_reset();

        // 0x00425ac4: Read first code
        unsigned int curCode = pak_decomp_read_code(src, g_pakDecompCodeSize);
        if (curCode == 0x100) {
            return outPos;
        }

        // 0x00425ade: Output first character
        ((unsigned char*)dst)[outPos] = (unsigned char)curCode;
        outPos++;
        unsigned int prevCode = curCode;

        // The original tracks the first character of the PREVIOUSLY decoded
        // string separately from the previous code (local_4 vs local_8). They
        // only coincide while codes are single characters, so they must not be
        // conflated — the KwKwK case below appends this character.
        unsigned int prevFirstChar = curCode;

        // 0x00425aee: Main decompression loop
        while (true) {
            curCode = pak_decomp_read_code(src, g_pakDecompCodeSize);

            // 0x100 = end of data
            if (curCode == 0x100) {
                return outPos;
            }
            // 0x102 = reset dictionary (restart outer loop)
            if (curCode == 0x102) {
                break;
            }
            // 0x101 = increase code size
            if (curCode == 0x101) {
                g_pakDecompCodeSize++;
                continue;
            }

            // 0x00425b20: KwKwK case — the code is not in the table yet, so
            // decode the PREVIOUS string and append its first character. That
            // trailing character goes in stringBuf[0], which the reversed output
            // loop below emits last.
            unsigned int lookupCode = curCode;
            bool special = (g_pakDecompNextCode <= curCode);
            if (special) {
                g_pakStringBuf[0] = (char)prevFirstChar;
                lookupCode = prevCode;
            }

            // 0x00425b3d: Decode string (reversed into g_pakStringBuf)
            int charCount = pak_decomp_decode_string(special ? 1 : 0, lookupCode);

            // 0x00425b50: The decoded string is reversed, so its first character
            // is the last one written. The original reads this uniformly, with no
            // special-case branch.
            char firstChar = g_pakStringBuf[charCount - 1];
            prevFirstChar = (unsigned int)firstChar;

            // 0x00425b64: Emit the string forwards by walking the buffer back
            // down to index 0 (which is the appended char in the KwKwK case).
            for (int i = charCount; i != 0; i--) {
                ((unsigned char*)dst)[outPos] = (unsigned char)g_pakStringBuf[i - 1];
                outPos++;
            }

            // 0x00425b90: Add the new dictionary entry. Its prefix is the code
            // from the PREVIOUS iteration, so prevCode must not be advanced
            // until after this write.
            unsigned int newIdx = g_pakDecompNextCode;
            g_pakDecompNextCode = newIdx + 1;
            g_pakDict[newIdx].prefix = (int)prevCode;
            g_pakDict[newIdx].ch = firstChar;

            // 0x00425ba9: Update state for next iteration
            prevCode = curCode;
        }
    } while (true);
}
#endif
