// FMV backend for KallistiOS: the plat_video_* functions behind
// src/video/VideoPlayback.cpp, which owns the state machine, the skip rules
// and the prologue's scenario cut. This file only plays what it is told.
//
// The movies are the PC game's own files, unconverted: AVI containers with
// Cinepak video and PCM sound (movie_avi.cpp reads both). The file is read
// in order on the game thread, a little ahead of the picture: sound goes
// straight to the mixer's movie buffer, video chunks wait in a short queue
// until their frame is due. Nothing else runs during a movie, so no reader
// thread is needed, and the disc is read through the same routine as every
// other file.
//
// The picture follows the sound. The mixer reports when the first sound of a
// part reaches the speakers; frames are due by the wall clock from that
// moment, less however long the soundtrack has since had to wait for the
// disc - so a slow read delays both together instead of letting them part.
//
// The prologue is played in two parts for Jill, with a stretch in the middle
// left out. Told in advance where the second part starts (Re1DcMovieThenFrom),
// the reader goes straight on to it when it has read the first, well before
// the first has finished playing: the second part's sound is queued directly
// behind the first's and its frames behind the first's frames, so the join
// costs neither a silence nor a held picture while the disc seeks.
#include "../../src/Globals.h"
#include "../../src/platform/platform.h"
#include "movie_avi.h"
#include <kos.h>
#include <kos/fs.h>
#include <fcntl.h>
#include <malloc.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern bool Re1DcReadCdBytes(int file, void *destination, size_t bytes);
extern bool Re1DcMovieSurfaceCreate(void);
extern void Re1DcMovieSurfaceDestroy(void);
extern void Re1DcMoviePresent(const uint16_t *pixels, int width, int height);
extern int  Re1DcMovieAudioRate(void);
extern bool Re1DcMovieAudioBegin(void);
extern bool Re1DcMovieAudioHeardAtMs(uint32_t *ms);
extern uint32_t Re1DcMovieAudioSpace(void);
extern void Re1DcMovieAudioWrite(const int16_t *frames, uint32_t count);
extern void Re1DcMovieAudioExpectMore(bool more);
extern uint32_t Re1DcMovieAudioStarvedFrames(void);
extern void Re1DcMovieAudioEnd(void);

// Movie counters for the diagnostics overlay: frames shown, frames that were
// decoded but never shown because the picture was behind, the longest a tick
// spent reading and decoding (ms), and sound frames lost to a slow disc.
uint32_t g_Re1DcMovieStats[4] = {};

namespace {

// Video frames kept read ahead of the picture: 0.6 s at 10 frames a second.
// The file carries each frame's sound further ahead still, so the mixer is
// always supplied for longer than this.
constexpr int kQueueFrames = 6;
constexpr size_t kAudioChunkBytes = 8192;
// If a part's sound has not reached the mixer this long after the part was
// ready, it has none (or there is no mixer): play by the wall clock alone.
constexpr uint32_t kSoundStartTimeoutMs = 1000;

struct QueuedFrame {
    uint8_t *data;
    uint32_t size;
    int frame;                    // its index in the file
    int due;                      // the clock frame at which it is decoded
    bool show;                    // false: only decoded, on the way to a part's first frame
};

file_t s_file = FILEHND_INVALID;
uint32_t s_fileSize = 0;
uint32_t s_filePosition = 0;      // where the handle is, to skip needless seeks
MovieIO s_io = {};
MovieInfo s_info = {};
MovieReader s_reader = {};
CinepakDecoder s_decoder = {};
uint16_t *s_frame = nullptr;

QueuedFrame s_queue[kQueueFrames] = {};
int s_queueHead = 0;
int s_queueCount = 0;

uint32_t s_audioRemaining = 0;    // bytes left of the sound span being read
uint32_t s_audioPosition = 0;
uint32_t s_audioPhase = 0;        // resampling position, 16.16
uint32_t s_audioStep = 0x10000;   // source frames per output frame, 16.16
bool s_fileEnded = false;         // the reader has nothing more for this part

int s_shownFrame = -1;            // index of the frame in s_frame
int s_shownDue = -1;              // ...and the clock frame it was due at
int s_baseFrame = 0;              // clock frame at which the clock reads zero
int s_dueOffset = 0;              // clock frame = file frame + this
int s_showFrom = 0;               // file frames before this are decoded, not shown
int s_playToFrame = 0;
int s_thenFrom = -1;              // where the next part starts, if announced
int s_joinedFrom = -1;            // the part the reader has already gone on to
uint64_t s_clockStartMs = 0;      // when the part was ready to play
bool s_hasSound = false;          // sound is being queued
bool s_soundClock = false;        // ...and the picture is timed from it
bool s_firstPending = false;      // the part's first frame is not on screen yet
BOOL s_active = FALSE;
BOOL s_endEvent = FALSE;

bool io_read(void *, void *destination, size_t bytes) {
    if(!Re1DcReadCdBytes((int)s_file, destination, bytes)) return false;
    s_filePosition += (uint32_t)bytes;
    return true;
}
bool io_seek(void *, uint32_t offset) {
    if(offset == s_filePosition) return true;
    if(fs_seek(s_file, (off_t)offset, SEEK_SET) < 0) return false;
    s_filePosition = offset;
    return true;
}

void drop_queue(void) {
    while(s_queueCount > 0) {
        free(s_queue[s_queueHead].data);
        s_queue[s_queueHead] = {};
        s_queueHead = (s_queueHead + 1) % kQueueFrames;
        --s_queueCount;
    }
    s_queueHead = 0;
}

// Milliseconds of the part's picture time that have passed; negative while
// its first sound is still on the way to the speakers.
int64_t clock_ms(void) {
    const uint64_t now = timer_ms_gettime64();
    if(s_soundClock) {
        uint32_t heardAt = 0;
        if(Re1DcMovieAudioHeardAtMs(&heardAt)) {
            const int64_t elapsed = (int32_t)((uint32_t)now - heardAt);
            const int64_t starved = Re1DcMovieAudioStarvedFrames();
            return elapsed - starved * 1000 / Re1DcMovieAudioRate();
        }
        if(now - s_clockStartMs < kSoundStartTimeoutMs) return -1;
        s_soundClock = false;
        s_clockStartMs = now;
    }
    return (int64_t)(now - s_clockStartMs);
}

// Convert a piece of the file's PCM to the mixer's format and queue it.
// `bytes` is a whole number of source frames.
void queue_sound(const uint8_t *source, size_t bytes) {
    const uint32_t channels = s_info.audioChannels;
    const uint32_t sampleBytes = s_info.audioBits / 8;
    const uint32_t frameBytes = channels * sampleBytes;
    const uint32_t frames = (uint32_t)(bytes / frameBytes);
    int16_t out[512];
    uint32_t count = 0;
    while((s_audioPhase >> 16) < frames) {
        const uint8_t *frame = source + (size_t)(s_audioPhase >> 16) * frameBytes;
        int left, right;
        if(sampleBytes == 1) {
            left = ((int)frame[0] - 128) << 8;
            right = channels > 1 ? ((int)frame[1] - 128) << 8 : left;
        } else {
            left = (int16_t)(frame[0] | (frame[1] << 8));
            right = channels > 1 ? (int16_t)(frame[2] | (frame[3] << 8)) : left;
        }
        out[count * 2] = (int16_t)left;
        out[count * 2 + 1] = (int16_t)right;
        if(++count == 256) {
            Re1DcMovieAudioWrite(out, count);
            count = 0;
        }
        s_audioPhase += s_audioStep;
    }
    if(count) Re1DcMovieAudioWrite(out, count);
    s_audioPhase -= frames << 16;
}

// While one of these is alive the game thread is reading the movie, and an
// empty sound buffer means the disc is behind. At any other time it means
// the part's sound is over - the files end with video chunks that have no
// sound after them - and must not hold the picture back.
struct ReadingFile {
    ReadingFile() { Re1DcMovieAudioExpectMore(true); }
    ~ReadingFile() { Re1DcMovieAudioExpectMore(false); }
};

// Read on through the part until enough frames are queued. Returns false on
// a read error, which ends the movie.
bool fill_queue(void) {
    static uint8_t buffer[kAudioChunkBytes];
    const ReadingFile reading;
    while(!s_fileEnded) {
        // Finish the sound span in hand first, as space allows.
        if(s_audioRemaining > 0) {
            const uint32_t frameBytes = s_info.audioChannels * (s_info.audioBits / 8);
            if(!s_hasSound || s_audioRemaining < frameBytes) {
                s_audioRemaining = 0;
                continue;
            }
            // Source frames whose output is sure to fit in the buffer.
            const uint32_t space = Re1DcMovieAudioSpace();
            uint64_t fit = space > 1 ? ((uint64_t)(space - 1) * s_audioStep) >> 16 : 0;
            if(fit > kAudioChunkBytes / frameBytes) fit = kAudioChunkBytes / frameBytes;
            if(fit > s_audioRemaining / frameBytes) fit = s_audioRemaining / frameBytes;
            if(fit == 0) return true;                   // the buffer is full
            const uint32_t bytes = (uint32_t)fit * frameBytes;
            if(!io_seek(nullptr, s_audioPosition) || !io_read(nullptr, buffer, bytes))
                return false;
            queue_sound(buffer, bytes);
            s_audioPosition += bytes;
            s_audioRemaining -= bytes;
            continue;
        }
        if(s_queueCount >= kQueueFrames) return true;

        uint32_t position = 0, size = 0;
        int frame = -1;
        const MovieRead kind = movie_reader_next(&s_reader, &position, &size, &frame);
        if(kind == MOVIE_READ_ERROR) return false;
        if(kind == MOVIE_READ_END) {
            // An announced second part: carry on into it. Its first frame
            // is due one frame after the first part's last. The state
            // machine gets its end-of-part notice now and answers with
            // plat_video_play_from, which finds the part already under way.
            if(s_thenFrom >= 0 && s_playToFrame > 0) {
                const int from = s_thenFrom;
                const int due = s_playToFrame + 1 + s_dueOffset;
                s_thenFrom = -1;
                if(movie_reader_start(&s_reader, from, -1)) {
                    s_dueOffset = due - from;
                    s_showFrom = from;
                    s_playToFrame = 0;
                    s_joinedFrom = from;
                    s_endEvent = TRUE;
                    continue;
                }
            }
            s_fileEnded = true;
            break;
        }
        if(kind == MOVIE_READ_SOUND) {
            s_audioRemaining = size;
            s_audioPosition = position;
            continue;
        }
        QueuedFrame &slot = s_queue[(s_queueHead + s_queueCount) % kQueueFrames];
        slot.size = size;
        slot.frame = frame;
        slot.show = frame >= s_showFrom;
        slot.due = (slot.show ? frame : s_showFrom) + s_dueOffset;
        slot.data = nullptr;
        if(size > 0) {
            slot.data = (uint8_t *)malloc(size);
            if(!slot.data || !io_seek(nullptr, position) ||
               !io_read(nullptr, slot.data, size)) {
                free(slot.data);
                slot.data = nullptr;
                return false;
            }
        }
        ++s_queueCount;
    }
    return true;
}

// Decode the next queued frame into s_frame. True if it is one to show.
bool decode_next(void) {
    if(s_queueCount == 0) return false;
    QueuedFrame &slot = s_queue[s_queueHead];
    // An empty chunk is a dropped frame: the picture simply repeats.
    if(slot.size > 0) cinepak_decode(&s_decoder, slot.data, slot.size);
    const bool show = slot.show;
    s_shownFrame = slot.frame;
    s_shownDue = slot.due;
    free(slot.data);
    slot = {};
    s_queueHead = (s_queueHead + 1) % kQueueFrames;
    --s_queueCount;
    return show;
}

void end_segment(void) {
    s_active = FALSE;
    s_endEvent = TRUE;
}

void close_file(void) {
    drop_queue();
    movie_reader_free(&s_reader);
    if(s_file != FILEHND_INVALID) fs_close(s_file);
    s_file = FILEHND_INVALID;
    cinepak_free(&s_decoder);
    free(s_frame);
    s_frame = nullptr;
}

// Get the part that starts at `frame` ready: its sound queued from that
// frame's moment, its picture decoded up to that frame (from the keyframe
// before it) but not shown. The tick shows it when its sound is heard.
bool start_at(int frame) {
    drop_queue();
    s_audioRemaining = 0;
    s_audioPhase = 0;
    s_fileEnded = false;
    s_shownFrame = -1;
    s_shownDue = -1;
    s_baseFrame = frame;
    s_dueOffset = 0;
    s_showFrom = frame;
    s_joinedFrom = -1;
    if(!movie_reader_start(&s_reader, frame, s_playToFrame > 0 ? s_playToFrame : -1))
        return false;

    s_hasSound = s_info.hasAudio && Re1DcMovieAudioBegin();
    s_soundClock = s_hasSound;
    s_audioStep = s_hasSound
        ? (uint32_t)(((uint64_t)s_info.audioRate << 16) / (uint32_t)Re1DcMovieAudioRate())
        : 0x10000;
    if(s_audioStep == 0) s_audioStep = 1;

    bool ready = false;
    while(!ready) {
        if(s_queueCount == 0) {
            if(s_fileEnded) break;
            if(!fill_queue()) return false;
            if(s_queueCount == 0) break;
        }
        ready = decode_next();
    }
    if(!ready) return false;
    if(!fill_queue()) return false;
    s_firstPending = true;
    s_clockStartMs = timer_ms_gettime64();
    return true;
}

} // namespace

BOOL plat_video_init(void) { return TRUE; }

// Announce that the part being played, which stops early, will be followed
// by one starting at `fromFrame` - see the top of the file.
void Re1DcMovieThenFrom(int fromFrame) {
    if(s_file != FILEHND_INVALID && s_playToFrame > 0) s_thenFrom = fromFrame;
}

BOOL plat_video_open_and_play(const char *path, int playToFrame) {
    plat_video_close();
    memset(g_Re1DcMovieStats, 0, sizeof(g_Re1DcMovieStats));
    if(!path) return FALSE;
    s_file = fs_open(path, O_RDONLY);
    if(s_file == FILEHND_INVALID) {
        printf("RE1 movie: cannot open %s\n", path);
        return FALSE;
    }
    const ssize_t total = fs_total(s_file);
    s_fileSize = total > 0 ? (uint32_t)total : 0;
    s_filePosition = 0;
    s_io = { nullptr, io_read, io_seek };
    if(!movie_open(&s_io, &s_info) || !s_info.cinepak ||
       s_info.width > 512 || s_info.height > 256) {
        printf("RE1 movie: %s is not a movie this player reads\n", path);
        close_file();
        return FALSE;
    }
    movie_reader_init(&s_reader, &s_io, &s_info, s_fileSize);
    s_frame = (uint16_t *)memalign(32, (size_t)s_info.width * s_info.height * 2);
    if(!s_frame || !cinepak_init(&s_decoder, s_info.width, s_info.height, s_frame) ||
       !Re1DcMovieSurfaceCreate()) {
        printf("RE1 movie: out of memory for %s\n", path);
        plat_video_close();
        return FALSE;
    }
    // The screen goes black until the first frame is due.
    memset(s_frame, 0, (size_t)s_info.width * s_info.height * 2);
    Re1DcMoviePresent(s_frame, (int)s_info.width, (int)s_info.height);
    s_playToFrame = playToFrame;
    s_thenFrom = -1;
    // A part that stops early is followed by one that starts in mid-file.
    // Fetch the index that needs now, not in the middle of the film.
    if(playToFrame > 0) movie_reader_load_index(&s_reader);
    if(!start_at(0)) {
        printf("RE1 movie: nothing to play in %s\n", path);
        plat_video_close();
        return FALSE;
    }
    s_active = TRUE;
    s_endEvent = FALSE;
    printf("RE1 movie: %s, %lux%lu, %lu frames at %lu/%lu, sound %s\n", path,
           (unsigned long)s_info.width, (unsigned long)s_info.height,
           (unsigned long)s_info.frameCount, (unsigned long)s_info.rate,
           (unsigned long)s_info.scale, s_hasSound ? "on" : "off");
    return TRUE;
}

void plat_video_play_from(int fromFrame) {
    if(s_file == FILEHND_INVALID) return;
    if(s_joinedFrom == fromFrame) return;       // already reading it
    s_playToFrame = 0;
    s_thenFrom = -1;
    s_endEvent = FALSE;
    s_active = start_at(fromFrame) ? TRUE : FALSE;
    if(!s_active) s_endEvent = TRUE;
}

void plat_video_stop(void) {
    s_active = FALSE;
    Re1DcMovieAudioEnd();
}

void plat_video_close(void) {
    s_active = FALSE;
    s_endEvent = FALSE;
    Re1DcMovieAudioEnd();
    close_file();
    Re1DcMovieSurfaceDestroy();
}

BOOL plat_video_is_active(void) { return s_active; }

BOOL plat_video_take_end_event(void) {
    if(!s_endEvent) return FALSE;
    s_endEvent = FALSE;
    return TRUE;
}

void plat_video_tick(void) {
    if(!s_active || s_file == FILEHND_INVALID) return;
    const uint64_t started = timer_ms_gettime64();
    if(!fill_queue()) {
        printf("RE1 movie: read error, ending the movie\n");
        end_segment();
        return;
    }

    const int64_t ms = clock_ms();
    if(ms >= 0) {
        const int target = s_baseFrame +
            (int)((uint64_t)ms * s_info.rate / ((uint64_t)s_info.scale * 1000));
        int decoded = 0;
        while(s_queueCount > 0 || !s_fileEnded) {
            if(s_queueCount == 0) {
                if(!fill_queue()) { end_segment(); return; }
                if(s_queueCount == 0) break;
            }
            if(s_queue[s_queueHead].due > target) break;
            if(decode_next()) ++decoded;
        }
        if(decoded > 0 || s_firstPending) {
            Re1DcMoviePresent(s_frame, (int)s_info.width, (int)s_info.height);
            s_firstPending = false;
            ++g_Re1DcMovieStats[0];
            if(decoded > 1) g_Re1DcMovieStats[1] += (uint32_t)(decoded - 1);
        }
        // The part is over when its last frame has had its time on screen.
        if(s_fileEnded && s_queueCount == 0 && target > s_shownDue)
            end_segment();
    }
    const uint32_t spent = (uint32_t)(timer_ms_gettime64() - started);
    if(spent > g_Re1DcMovieStats[2]) g_Re1DcMovieStats[2] = spent;
    if(s_hasSound)
        g_Re1DcMovieStats[3] = Re1DcMovieAudioStarvedFrames();
}

void plat_video_set_window_mode(BOOL) {}
