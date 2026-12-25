// Dreamcast platform services used by the shared PC game code.
// These are concrete file/time services, not replacements for game logic.
#include "../../src/platform/platform.h"
#include <kos.h>
#include <kos/fs.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

DWORD plat_time_ms(void) {
    return (DWORD)timer_ms_gettime64();
}

void plat_sleep_ms(DWORD milliseconds) {
    thd_sleep(milliseconds);
}

// A room load resolves dozens of paths from the same Stage directory. A
// readdir() for every component of every file repeats the disc directory scan
// while the message task cannot advance. Cache each directory's actual names
// after its first scan; matching stays case-insensitive, as on the PC.
struct CaseEntry {
    CaseEntry *next;
    // Name bytes follow this allocation.
};
struct CaseDirectory {
    CaseDirectory *next;
    CaseEntry *entries;
    char *path;
    bool complete;
};
static CaseDirectory *s_caseDirectories;

static const char *case_entry_name(const CaseEntry *entry) {
    return (const char *)(entry + 1);
}

static CaseDirectory *find_case_directory(const char *path) {
    for(CaseDirectory *dir = s_caseDirectories; dir; dir = dir->next)
        if(strcmp(dir->path, path) == 0) return dir;
    return NULL;
}

static const char *resolve_case_component(const char *dir_path,
                                          const char *component) {
    CaseDirectory *cached = find_case_directory(dir_path);
    if(cached) {
        for(CaseEntry *entry = cached->entries; entry; entry = entry->next)
            if(strcasecmp(case_entry_name(entry), component) == 0)
                return case_entry_name(entry);
        if(cached->complete) return component;
    }

    DIR *dir = opendir(dir_path);
    if(!dir) return component;
    if(!cached) {
        cached = (CaseDirectory *)calloc(1, sizeof(*cached));
        if(cached) {
            cached->path = strdup(dir_path);
            if(!cached->path) { free(cached); cached = NULL; }
            else {
                cached->next = s_caseDirectories;
                s_caseDirectories = cached;
            }
        }
    }
    const char *matched = component;
    bool complete = cached != NULL;
    struct dirent *entry;
    while((entry = readdir(dir)) != NULL) {
        const size_t len = strlen(entry->d_name) + 1;
        CaseEntry *copy = cached
            ? (CaseEntry *)malloc(sizeof(CaseEntry) + len) : NULL;
        if(copy) {
            memcpy(copy + 1, entry->d_name, len);
            copy->next = cached->entries;
            cached->entries = copy;
            if(strcasecmp(entry->d_name, component) == 0)
                matched = case_entry_name(copy);
        } else {
            complete = false;
        }
    }
    closedir(dir);
    if(cached) cached->complete = complete;
    return matched;
}

// PC data paths use '\\' and arbitrary case. KOS's /cd filesystem is
// case-sensitive, so resolve each existing component against the directory.
const char *plat_normalize_path(const char *path, char *buffer, size_t size) {
    if(!path || !buffer || !size) return path;
    char input[1024];
    size_t input_size = strlen(path);
    if(input_size >= sizeof(input)) return path;
    for(size_t i = 0; i <= input_size; ++i)
        input[i] = path[i] == '\\' ? '/' : path[i];

    char resolved[1024] = {};
    size_t out = 0;
    size_t pos = 0;
    if(input[0] == '/') {
        resolved[out++] = '/';
        pos = 1;
    }
    else if(input[0] == '.' && input[1] == '/') {
        resolved[out++] = '.';
        resolved[out++] = '/';
        pos = 2;
    }
    while(pos < input_size) {
        while(input[pos] == '/') ++pos;
        if(pos >= input_size) break;
        size_t end = pos;
        while(end < input_size && input[end] != '/') ++end;
        size_t component_size = end - pos;
        if(component_size >= 256 || out + component_size + 2 > sizeof(resolved))
            return path;

        char component[256];
        memcpy(component, input + pos, component_size);
        component[component_size] = '\0';
        if(strcmp(component, ".") != 0) {
            const char *dir_path = out ? resolved : ".";
            const char *actual = resolve_case_component(dir_path, component);
            if(actual != component) {
                strncpy(component, actual, sizeof(component) - 1);
                component[sizeof(component) - 1] = '\0';
                component_size = strlen(component);
            }
            if(out && resolved[out - 1] != '/') resolved[out++] = '/';
            if(out + component_size + 1 > sizeof(resolved)) return path;
            memcpy(resolved + out, component, component_size);
            out += component_size;
            resolved[out] = '\0';
        }
        pos = end;
    }
    if(input_size && input[input_size - 1] == '/' && out &&
       resolved[out - 1] != '/' && out + 1 < sizeof(resolved))
        resolved[out++] = '/';
    resolved[out] = '\0';
    if(out >= size) return path;
    memcpy(buffer, resolved, out + 1);
    return buffer;
}

BOOL plat_exe_dir(char *out, size_t size) {
    // A self-boot CDI mounts its data at /cd. AssetPath config points here.
    if(!out || size < 4) return FALSE;
    memcpy(out, "/cd", 4);
    return TRUE;
}

BOOL plat_path_is_absolute(const char *path) {
    return path && path[0] == '/' ? TRUE : FALSE;
}

BOOL plat_mkdir(const char *path) {
    char normalized[1024];
    const char *name = plat_normalize_path(path, normalized,
                                            sizeof(normalized));
    if(mkdir(name, 0755) == 0) return TRUE;
    return errno == EEXIST ? TRUE : FALSE;
}

BOOL plat_file_write(const char *path, const void *data, size_t size) {
    char normalized[1024];
    FILE *file = fopen(plat_normalize_path(path, normalized,
                                            sizeof(normalized)), "wb");
    if(!file) return FALSE;
    size_t written = fwrite(data, 1, size, file);
    fclose(file);
    return written == size ? TRUE : FALSE;
}

size_t plat_readable_bytes(const void *pointer) {
    // SH-4 P1/P2 aliases map the Dreamcast's 16 MiB RAM at physical
    // 0x0c000000..0x0cffffff. Bound TIM reads by that real mapped region.
    if(!pointer) return 0;
    const uintptr_t physical = (uintptr_t)pointer & 0x1fffffffu;
    if(physical < 0x0c000000u || physical >= 0x0d000000u) return 0;
    return (size_t)(0x0d000000u - physical);
}

// This installed KOS revision rounds a DMA stream up to a whole 2048-byte
// sector, but a normal file read stops at the logical EOF. Closing a file
// whose size is not sector-aligned then aborts the still-live GD-ROM stream.
// That can hard-hang actual ODE hardware even though Flycast recovers. Read
// through the ISO sector cache with an explicitly non-32-byte-aligned target:
// iso_read's DMA and multi-sector branches both require 32-byte alignment.
// Copy only the exact logical bytes into the game's original destination.
static bool read_cd_without_stream(file_t file, void *destination, size_t bytes) {
    alignas(32) uint8_t sector[2048 + 1];
    uint8_t *out = (uint8_t *)destination;
    size_t done = 0;
    while(done < bytes) {
        const size_t wanted = bytes - done < 2048 ? bytes - done : 2048;
        const ssize_t got = fs_read(file, sector + 1, wanted);
        if(got <= 0 || (size_t)got > wanted) return false;
        memcpy(out + done, sector + 1, (size_t)got);
        done += (size_t)got;
    }
    return true;
}

// The same safe read for callers that keep a file open and read it in pieces
// (the audio backend's disc streaming). `file` is a KOS file_t.
bool Re1DcReadCdBytes(int file, void *destination, size_t bytes) {
    return read_cd_without_stream((file_t)file, destination, bytes);
}

#ifdef RE1DC_DIRECT_OPENING_TEST
// Every sector read the ISO9660 driver makes comes through here: build_live.sh
// links with --wrap=cdrom_read_sectors_ex. When the drive answers a read with
// "disc changed" (ERR_DISC_CHG) or "not ready" (ERR_NO_DISC), this KOS
// revision's bread_cache() calls init_percd() while it still holds its own
// cache_mutex and iso_read()'s fh_mutex; init_percd() -> iso_reset() ->
// iso_break_all() locks fh_mutex again, and that non-recursive mutex stops the
// game with "mutex.c:157 m->type == MUTEX_TYPE_RECURSIVE". So the answer never
// reaches it: clear the drive's notice the way init_percd() does
// (cdrom_reinit) and read again. If the drive keeps refusing, report a plain
// read error, which the driver turns into a failed fs_read (EIO) instead.
// A real lid opening is still seen by the driver's own vblank check, which
// reinitialises the disc on the next fs_open with no lock held.
extern "C" int __real_cdrom_read_sectors_ex(void *buffer, uint32_t sector,
                                            size_t count, bool dma);
extern "C" volatile uint32_t g_Re1DcCdRetries = 0;   // drive refusals retried
extern "C" volatile uint32_t g_Re1DcCdLastRefusal = 0; // (error << 24) | sector
// Test switch, only ever set by the emulator harness: the next N reads come
// back "disc changed" (low byte N). With 0x100 set, that answer goes straight
// to the driver as in a build without this file's handling.
extern "C" volatile uint32_t g_Re1DcCdTestRefusals = 0;

extern "C" int __wrap_cdrom_read_sectors_ex(void *buffer, uint32_t sector,
                                            size_t count, bool dma) {
    int result = __real_cdrom_read_sectors_ex(buffer, sector, count, dma);
    if(g_Re1DcCdTestRefusals & 0xff) {
        --g_Re1DcCdTestRefusals;
        result = ERR_DISC_CHG;
        if(g_Re1DcCdTestRefusals & 0x100) return result;
    }
    // About three seconds in all, enough for a drive to spin back up.
    for(int attempt = 0; attempt < 30 &&
        (result == ERR_DISC_CHG || result == ERR_NO_DISC); ++attempt) {
        g_Re1DcCdLastRefusal = ((uint32_t)result << 24) | (sector & 0xffffffu);
        ++g_Re1DcCdRetries;
        printf("RE1 disc: read of sector %lu refused (%d), retry %d\n",
               (unsigned long)sector, result, attempt + 1);
        if(attempt) thd_sleep(100);
        cdrom_reinit();
        result = __real_cdrom_read_sectors_ex(buffer, sector, count, dma);
    }
    if(result == ERR_DISC_CHG || result == ERR_NO_DISC) result = ERR_SYS;
    return result;
}
#endif

void *plat_file_read_all(const char *path, size_t *out_size) {
    char normalized[1024];
    file_t file = fs_open(plat_normalize_path(path, normalized,
                                             sizeof(normalized)), O_RDONLY);
    if(file == FILEHND_INVALID) return NULL;
    const ssize_t bytes = fs_total(file);
    if(bytes < 0) { fs_close(file); return NULL; }
    size_t allocated = ((size_t)bytes & ~(size_t)3) + 0x10;
    void *contents = malloc(allocated);
    if(!contents || !read_cd_without_stream(file, contents, (size_t)bytes)) {
        free(contents);
        fs_close(file);
        return NULL;
    }
    fs_close(file);
    if(out_size) *out_size = (size_t)bytes;
    return contents;
}

size_t plat_file_read_into(const char *path, void *buffer, size_t capacity) {
    if(!buffer) return (size_t)-1;
    char normalized[1024];
    file_t file = fs_open(plat_normalize_path(path, normalized,
                                             sizeof(normalized)), O_RDONLY);
    if(file == FILEHND_INVALID) return (size_t)-1;
    const ssize_t bytes = fs_total(file);
    if(bytes >= 0 && (size_t)bytes > capacity) {
        printf("RE1 load: file too large %s (%lu > %lu bytes)\n",
               path, (unsigned long)bytes, (unsigned long)capacity);
        fs_close(file);
        return (size_t)-1;
    }
    const bool ok = bytes >= 0 &&
                    read_cd_without_stream(file, buffer, (size_t)bytes);
    fs_close(file);
    return ok ? (size_t)bytes : (size_t)-1;
}

int plat_file_open_read(const char *path, size_t *out_size) {
    char normalized[1024];
    file_t file = fs_open(plat_normalize_path(path, normalized,
                                             sizeof(normalized)), O_RDONLY);
    if(file == FILEHND_INVALID) return -1;
    const ssize_t bytes = fs_total(file);
    if(bytes < 0) { fs_close(file); return -1; }
    if(out_size) *out_size = (size_t)bytes;
    return (int)file;
}

bool plat_file_read_at(int file, size_t offset, void *buffer, size_t bytes) {
    if(fs_seek((file_t)file, (off_t)offset, SEEK_SET) != (off_t)offset)
        return false;
    return read_cd_without_stream((file_t)file, buffer, bytes);
}

void plat_file_close(int file) {
    fs_close((file_t)file);
}

void plat_debug_output(const char *message) {
    if(message) fputs(message, stderr);
}

BOOL plat_is_debugger_present(void) {
    // Retail consoles have no attached debugger. Diagnostic builds can opt
    // into the existing PC debug-print path and emit through KOS's console.
#ifdef RE1DC_DEBUG_LOG
    return TRUE;
#else
    return FALSE;
#endif
}

void crashlog_mark(const char *step) {
    if(step) fprintf(stderr, "RE1 Dreamcast step: %s\n", step);
}

DWORD plat_env_get(const char *name, char *buffer, DWORD size) {
    const char *value = getenv(name);
    if(!value || !buffer || !size) return 0;
    size_t length = strlen(value);
    if(length >= size) length = size - 1;
    memcpy(buffer, value, length);
    buffer[length] = '\0';
    return (DWORD)length;
}

[[noreturn]] extern void Re1DcReportFatal(const char *message);

void plat_fatal(const char *message) {
    fprintf(stderr, "RE1 Dreamcast fatal: %s\n", message ? message : "unknown");
    Re1DcReportFatal(message);
}

void plat_window_destroy(HWND) {
    // KOS owns the video output; there is no window object to destroy.
}

void plat_cursor_show(BOOL) {
    // Dreamcast video output has no host cursor.
}

void plat_audio_probe_and_cache_volume(void) {
    // AICA playback volume is process-local; no system volume is changed.
}

void plat_audio_restore_volume(void) {
    // Nothing to restore: the live sound backend controls only its stream.
}
