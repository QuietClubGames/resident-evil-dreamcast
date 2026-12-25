// Live PC-engine sound bank backend for KallistiOS. This target is separate
// from the existing movie/replay prototype until the runtime port is ready.
#include "../../src/Globals.h"
#include "../../src/marni/MarniSound.h"
#include "../../src/platform/platform.h"
#include "../../src/system/AssetPath.h"
#include "audio_mix.h"
#include <kos.h>
#include <kos/fs.h>
#include <dc/g2bus.h>
#include <dc/spu.h>
#include <dc/sound/sound.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/stream.h>
#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern volatile uint32_t g_Re1DcAudioPhase;
volatile uint32_t g_Re1DcAudioPollMaxMs = 0;
extern bool Re1DcReadCdBytes(int file, void *destination, size_t bytes);

// Sounds whose PCM data is larger than this are played from disc through a
// ring buffer instead of being read into main RAM whole. The music is 22 kHz
// 8-bit mono (about 11 CD sectors a second), yet a single track is 0.9-1.6 MB
// and three can be loaded at once, on a machine with roughly 8 MB of heap.
// Reading one in full is also a multi-second stall at every music change.
// Define as 0 to disable streaming and load every sound whole, as before.
#ifndef RE1DC_AUDIO_STREAM_THRESHOLD
#define RE1DC_AUDIO_STREAM_THRESHOLD (256 * 1024)
#endif

// Mixing on the sound chip. A sound short enough for the AICA's channels
// (kAicaMaxFrames) is also copied into sound RAM when it is loaded, and played
// there on two of the chip's channels - one sounding left, one right, each
// with its own level - so the SH-4 does not mix it. The level of each side is
// the mixer's own gain (volume, pan, Game Config level), set in the chip's
// 0.375 dB steps. Everything else - music and long voices, which stream or
// are longer than a channel can play, the movie soundtrack, and any sound
// that finds no free channel or sound RAM - goes through the mixer as
// before. Define RE1DC_AICA_MIX as 0 to leave it all to the mixer; at run
// time g_optAicaMix (debug menu, Quick Access) does the same for sounds
// started after it is turned off. It starts off: on a console the first
// version lost sounds (see aica_retire), and the chip path waits for a
// console to confirm the fix before it is the default again.
#ifndef RE1DC_AICA_MIX
#define RE1DC_AICA_MIX 1
#endif
int g_optAicaMix = 0;

namespace {
using re1dc_audio::Bank;
using re1dc_audio::kRate;
using re1dc_audio::kRampFrames;
using re1dc_audio::kRingFrames;
using re1dc_audio::kRingMask;
constexpr int kBankCount = 81; // original handles are 1..80
// KOS allocates this many bytes PER AICA channel and refills half the ring at
// a time. At 22.05 kHz, 4096 bytes/channel wrapped after only 93 ms: a CD
// stall could replay stale audio and leave the callback-driven voice status
// stuck. 8 KiB/channel gives the worker 186 ms per wrap. It was 16 KiB (372
// ms), but then each refill is 4096 frames mixed in one go: with the
// corridor's zombies that took 11 ms at once (Flycast), and the update it
// landed in ran late - the console's occasional hitch. Half the ring, half
// the burst, and sounds start sooner (93 ms after the game asks, not 186).
constexpr int kStreamBytes = 8192;
constexpr int kRetireFrames = 128;
constexpr int kRetireSlots = 16;
// The mixer works through a request this many frames at a time, so its
// accumulators stay in the cache.
constexpr int kMixBlockFrames = 256;
// Read ahead of the mixer when less than this is buffered; one refill then
// tops the ring up, so a real GD-ROM drive seeks to the track about once
// every second and a half rather than continuously.
constexpr uint32_t kRefillBelowFrames = kRingFrames / 2;
// Never fill the last frames before the mixer's position: the mixer reads
// without the stream lock, so written and unread regions must not meet.
constexpr uint32_t kRingGuardFrames = 1024;
// Loaded before CreateSound returns, so playback can start at once.
constexpr uint32_t kPrefillFrames = 8192;
// One disc read publishes at most this much, so data reaches the mixer as it
// arrives rather than after a whole refill.
constexpr uint32_t kFeedChunkFrames = 2048;
// The feeder holds the stream lock for at most this much reading per pass;
// the game thread needs that lock to start, restart or destroy a stream.
constexpr uint32_t kFeedSliceFrames = 8192;
constexpr size_t kWavHeaderProbe = 4096;


struct RetiredTail {
    int16_t left;
    int16_t right;
    uint16_t remaining;
};

Bank s_banks[kBankCount] = {};
RetiredTail s_retired[kRetireSlots] = {};
snd_stream_hnd_t s_stream = SND_STREAM_INVALID;
int16_t *s_output = nullptr;
mutex_t s_lock;        // bank playback state; held by the mixer callback
mutex_t s_streamLock;  // disc-stream state; held across feeder disc reads.
                       // Lock order: s_streamLock, then s_lock.
kthread_t *s_worker = nullptr;
kthread_t *s_feeder = nullptr;
volatile bool s_running = false;
bool s_ready = false;
bool s_suspended = false;
// Banks the pause screen holds (Re1DcAudioHold): not mixed and not advanced,
// so each carries on from where it was; sounds started meanwhile play.
static bool s_held[kBankCount];
uint32_t s_pollFailures = 0;
uint32_t s_latePolls = 0;
uint64_t s_lastPollMs = 0;
volatile uint32_t s_streamUnderrunFrames = 0;
uint32_t s_streamedBanks = 0;

// Movie soundtrack (video_kos.cpp): 22.05 kHz stereo frames written by the
// game thread and added to the mix by the callback. One writer, one reader,
// so the two counters need no lock; they count frames and never wrap in
// practice (27 hours at this rate).
//
// The files carry a frame's sound most of a second ahead of its picture, so
// the buffer has to hold that lead on top of the picture queue's own.
constexpr uint32_t kMovieRingFrames = 65536;        // about 3 s
constexpr uint32_t kMovieRingMask = kMovieRingFrames - 1;
int16_t *s_movieRing = nullptr;
volatile uint32_t s_movieWritten = 0;
volatile uint32_t s_movieRead = 0;
volatile bool s_movieActive = false;
volatile bool s_movieExpectMore = false;
volatile uint32_t s_movieStarvedFrames = 0;
// When the first frame written since Re1DcMovieAudioBegin went into the mix.
volatile bool s_movieMixStarted = false;
volatile uint32_t s_movieMixStartMs = 0;
// KOS refills the AICA ring half at a time, each half as the play cursor
// leaves it - so what the callback returns starts to be heard half a ring
// later (snd_stream_poll; the ring is kStreamBytes per channel).
constexpr uint32_t kStreamLatencyMs = kStreamBytes * 1000 / (kRate * 4);

uint16_t read16(const uint8_t *p) {
    return (uint16_t)(p[0] | (uint16_t)(p[1] << 8));
}
uint32_t read32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int clamp(int value, int low, int high) {
    return value < low ? low : (value > high ? high : value);
}

void update_gain(Bank &bank) {
    // DirectSound volume and pan are both measured in millibels. Unlike a
    // linear slider, -6000 mB is -60 dB, not 40 percent amplitude.
    const double amplitude = bank.volume <= -10000 ? 0.0 :
                             pow(10.0, (double)bank.volume / 2000.0);
    const double left = (double)(10000 - bank.pan) / 20000.0;
    const double right = (double)(10000 + bank.pan) / 20000.0;
    bank.gainLeft = (int16_t)(amplitude * left * 32767.0);
    bank.gainRight = (int16_t)(amplitude * right * 32767.0);
}

// Game Config's music and effects volume: ten steps, each about 3 dB below
// the one above it; 0 is silence. 256 = full.
const int kLevelSteps[11] = { 0, 12, 16, 23, 32, 45, 64, 91, 128, 181, 256 };

int bank_level(int index) {
    return kLevelSteps[clamp(index == g_BgmSoundBank ? g_optMusicVolume
                                                     : g_optEffectsVolume, 0, 10)];
}

// ---------------------------------------------------------------------------
// Mixing on the sound chip (RE1DC_AICA_MIX, above). Channel registers are
// written from the SH-4 over the G2 bus: KOS's sound driver only touches the
// channels it is told to, and these are reserved from it at start-up
// (snd_sfx_chn_alloc), so it never does. Its own commands would not do: their
// volume is 8-bit linear (6 dB a step near silence) and their pan the chip's
// 3 dB steps.
// ---------------------------------------------------------------------------
// LSA and LEA, a channel's loop start and end, are 16-bit sample counts.
constexpr uint32_t kAicaMaxFrames = 65534;
constexpr int kAicaVoices = 24;          // channel pairs: sounds at once
// After a key-off the channel fades out (release rate 31, about 4 ms).
// Neither the channel nor the sample memory it reads is reused before then.
constexpr uint32_t kAicaReleaseMs = 20;
// A one-shot's channels are taken back this long before it ends (see
// aica_retire); it plays on to its end.
constexpr uint32_t kAicaEndMarginMs = 3;
constexpr uintptr_t kAicaRegs = 0xa0700000;
constexpr int kAicaFreedSlots = 64;

struct AicaSound {          // a bank's copy in sound RAM
    uint32_t addr[2];       // samples for the left / right channel (the same for mono)
    uint32_t bytes;         // per channel
    uint32_t frames;
    uint32_t rate;
    uint32_t format;        // the chip's PCMS: 0 16-bit, 1 8-bit
    int voice;              // the voice it has, or -1
    uint64_t playingUntilMs;    // GetStatus: a one-shot's end, looping: forever
    uint64_t lastUseMs;     // its last sound may still be fading out until this
};
struct AicaVoice {
    int channel[2];         // hardware channels: left, right
    int bank;               // bank playing here, 0 when free
    bool looping;
    uint64_t endMs;         // a one-shot's end
    uint64_t freeAtMs;      // free, but fading out until then
    uint32_t reg0[2];       // the channels' play-control registers, without KYONEX
};
struct AicaFreed {
    uint32_t addr;
    uint64_t atMs;
};

AicaSound s_aicaSounds[kBankCount] = {};
AicaVoice s_aicaVoices[kAicaVoices] = {};
int s_aicaVoiceCount = 0;
AicaFreed s_aicaFreed[kAicaFreedSlots] = {};
uint32_t s_aicaPlays = 0;       // sounds started on the chip
uint32_t s_aicaMixed = 0;       // sounds started in the mixer instead
uint32_t s_aicaBytes = 0;       // sound RAM holding samples
uint32_t s_aicaRefused = 0;     // sounds that found no sound RAM
uint64_t s_aicaUploadUs = 0;    // time spent copying samples into sound RAM
uint32_t s_aicaUploadMaxUs = 0; // the longest single sound's copy
// The settings the channels' levels were last set for.
int s_aicaStamp[5] = { -1, -1, -1, -1, -1 };

inline void aica_write(int channel, int reg, uint32_t value) {
    g2_write_32(kAicaRegs + (uintptr_t)channel * 0x80 + (uintptr_t)reg, value);
}

// The chip's total level: attenuation in 0.375 dB steps, 255 the most.
uint32_t aica_total_level(double gain) {
    if(gain <= 0.0) return 255;
    const double steps = -20.0 * log10(gain) / 0.375 + 0.5;
    return steps <= 0.0 ? 0 : (steps >= 255.0 ? 255 : (uint32_t)steps);
}

// Set a voice's two channels to its bank's level: the mixer's gain for each
// side (update_gain), times the Game Config level. With Game Config's mono,
// both channels sound in the middle at half that, so each speaker gets the
// mean of the two - what the mixer gives. Called with s_lock held.
void aica_set_levels(AicaVoice &voice) {
    const Bank &bank = s_banks[voice.bank];
    const double level = s_suspended ? 0.0 : bank_level(voice.bank) / 256.0;
    double gain[2] = { bank.gainLeft / 32767.0 * level, bank.gainRight / 32767.0 * level };
    // DIPAN: 0x1F left only, 0x0F right only, 0 both at full.
    uint32_t pan[2] = { 0x1F, 0x0F };
    if(g_optSoundMono) {
        gain[0] *= 0.5;
        gain[1] *= 0.5;
        pan[0] = pan[1] = 0;
    }
    for(int side = 0; side < 2; ++side) {
        aica_write(voice.channel[side], 0x24, (0xFu << 8) | pan[side]);     // DISDL full, DIPAN
        aica_write(voice.channel[side], 0x28, (aica_total_level(gain[side]) << 8) | 0x24);
    }
}

// Take back the channels of one-shots that have ended or are about to, and
// key them off. A key event (KYONEX) applies every channel's key-on bit:
// it keys on a channel whose bit is set and that is keyed off, and keys off
// one whose bit is clear. A one-shot that has played to its end is still
// keyed on, so:
//  - its bit must be cleared, or the next event would start an ended
//    sound again (Flycast does; whether a console does is not known);
//  - and an event must follow that clearing before the channel is keyed on
//    again: a console ignores a key-on for a channel that is still keyed on,
//    so a voice cleared and keyed on in one go stayed silent. Flycast starts
//    it regardless, which hid this - on a console every menu sound after the
//    first was lost (only one sound at a time, always on the first voice),
//    and in play a sound was lost whenever no other sound's key event fell
//    between.
// So the event is made here, at once. It cuts at most the last
// kAicaEndMarginMs of a sound still sounding. Called with s_lock held.
void aica_retire(uint64_t now) {
    AicaVoice *retired = nullptr;
    for(int i = 0; i < s_aicaVoiceCount; ++i) {
        AicaVoice &voice = s_aicaVoices[i];
        if(!voice.bank || voice.looping || now + kAicaEndMarginMs < voice.endMs) continue;
        for(int side = 0; side < 2; ++side) aica_write(voice.channel[side], 0x00, voice.reg0[side]);
        s_aicaSounds[voice.bank].voice = -1;
        s_aicaSounds[voice.bank].lastUseMs = voice.endMs + kAicaReleaseMs;
        voice.bank = 0;
        voice.freeAtMs = voice.endMs + kAicaReleaseMs;
        retired = &voice;
    }
    if(retired) aica_write(retired->channel[0], 0x00, retired->reg0[0] | 0x8000);   // KYONEX
}

// Key a voice off: it fades out over the release. Called with s_lock held.
void aica_key_off(AicaVoice &voice, uint64_t now) {
    // A key-off is a key event too: ended one-shots first (aica_retire). If
    // this voice was one of them, it is finished already.
    const int bank = voice.bank;
    aica_retire(now);
    if(voice.bank != bank) return;
    aica_write(voice.channel[1], 0x00, voice.reg0[1]);
    aica_write(voice.channel[0], 0x00, voice.reg0[0] | 0x8000);   // KYONEX
    s_aicaSounds[voice.bank].voice = -1;
    s_aicaSounds[voice.bank].playingUntilMs = 0;
    s_aicaSounds[voice.bank].lastUseMs = now + kAicaReleaseMs;
    voice.bank = 0;
    voice.freeAtMs = now + kAicaReleaseMs;
}

// Start bank `index` on the chip, from its first sample. False when it has no
// copy in sound RAM, the chip is not in use, or no channels are free - the
// mixer plays it then. Called with s_lock held.
bool aica_play(int index, bool looping) {
    AicaSound &sound = s_aicaSounds[index];
    if(!g_optAicaMix || !sound.addr[0]) return false;
    const uint64_t now = timer_ms_gettime64();
    aica_retire(now);
    AicaVoice *voice = nullptr;
    if(sound.voice >= 0) {
        // Playing already: start again on the same channels, as the mixer
        // rewinds a bank.
        voice = &s_aicaVoices[sound.voice];
        aica_key_off(*voice, now);
        // Let the chip act on the key-off (it works a sample, 23 us, at a
        // time) before the key-on that follows.
        const uint64_t keyedOff = timer_us_gettime64();
        while(timer_us_gettime64() - keyedOff < 30) {}
    }
    if(!voice) {
        for(int i = 0; i < s_aicaVoiceCount; ++i) {
            if(!s_aicaVoices[i].bank && now >= s_aicaVoices[i].freeAtMs) {
                voice = &s_aicaVoices[i];
                break;
            }
        }
    }
    if(!voice) {
        ++s_aicaMixed;
        return false;
    }
    voice->bank = index;
    voice->looping = looping;
    sound.voice = (int)(voice - s_aicaVoices);
    // The pitch: OCT (signed, bits 14-11) and FNS (bits 9-0), the rate being
    // 44100 * 2^OCT * (1 + FNS / 1024) - as KOS's driver works it out.
    uint32_t base = 5644800;
    int octave = 7;
    while(sound.rate < base && octave > -8) {
        base >>= 1;
        --octave;
    }
    const uint32_t pitch = ((uint32_t)(octave & 0xF) << 11) | (((sound.rate << 10) / base) & 1023);
    for(int side = 0; side < 2; ++side) {
        const int channel = voice->channel[side];
        const uint32_t addr = sound.addr[side];
        voice->reg0[side] = (sound.format << 7) | ((addr >> 16) & 0x7F) | (looping ? 0x200 : 0);
        aica_write(channel, 0x00, voice->reg0[side]);      // KYONB clear
        aica_write(channel, 0x04, addr & 0xFFFF);           // SA
        aica_write(channel, 0x08, 0);                       // LSA
        aica_write(channel, 0x0C, sound.frames);            // LEA
        aica_write(channel, 0x10, 0x1F);                    // AR 31, no decay
        aica_write(channel, 0x14, 0x1F);                    // RR 31
        aica_write(channel, 0x18, pitch);
        aica_write(channel, 0x1C, 0);                       // no LFO
        aica_write(channel, 0x20, 0);                       // no DSP send
    }
    aica_set_levels(*voice);
    // Both keyed on together: the right channel's bit, then the left's with
    // KYONEX, which starts every channel whose bit is set.
    aica_write(voice->channel[1], 0x00, voice->reg0[1] | 0x4000);
    aica_write(voice->channel[0], 0x00, voice->reg0[0] | 0xC000);
    voice->reg0[0] &= ~0x4000u;
    voice->reg0[1] &= ~0x4000u;
    voice->endMs = now + ((uint64_t)sound.frames * 1000 + sound.rate - 1) / sound.rate;
    sound.playingUntilMs = looping ? UINT64_MAX : voice->endMs;
    ++s_aicaPlays;
    return true;
}

bool aica_playing(int index) {
    return timer_ms_gettime64() < s_aicaSounds[index].playingUntilMs;
}

void aica_stop(int index) {
    if(s_aicaSounds[index].voice >= 0)
        aica_key_off(s_aicaVoices[s_aicaSounds[index].voice], timer_ms_gettime64());
    s_aicaSounds[index].playingUntilMs = 0;
}

// Free sample memory whose last sound has faded out.
void aica_flush_freed(bool wait) {
    for(int i = 0; i < kAicaFreedSlots; ++i) {
        AicaFreed &freed = s_aicaFreed[i];
        if(!freed.addr) continue;
        const uint64_t now = timer_ms_gettime64();
        if(now < freed.atMs) {
            if(!wait) continue;
            thd_sleep((int)(freed.atMs - now) + 1);
        }
        snd_mem_free(freed.addr);
        freed.addr = 0;
    }
}

void aica_free_later(uint32_t addr, uint64_t atMs) {
    if(!addr) return;
    if(timer_ms_gettime64() >= atMs) {
        snd_mem_free(addr);
        return;
    }
    for(int pass = 0; pass < 2; ++pass) {
        for(int i = 0; i < kAicaFreedSlots; ++i) {
            if(!s_aicaFreed[i].addr) {
                s_aicaFreed[i].addr = addr;
                s_aicaFreed[i].atMs = atMs;
                return;
            }
        }
        aica_flush_freed(true);
    }
    snd_mem_free(addr);     // not reached: the flush empties every slot
}

// Release a bank's sound RAM: stop it there first. Called with s_lock held
// (the free itself may be deferred past the fade).
void aica_release(int index) {
    AicaSound &sound = s_aicaSounds[index];
    if(!sound.addr[0]) return;
    aica_stop(index);
    s_aicaBytes -= sound.bytes * (sound.addr[1] != sound.addr[0] ? 2 : 1);
    aica_free_later(sound.addr[0], sound.lastUseMs);
    if(sound.addr[1] != sound.addr[0]) aica_free_later(sound.addr[1], sound.lastUseMs);
    sound = {};
    sound.voice = -1;
}

// Copy a loaded bank's samples into sound RAM, in the chip's formats: 8-bit
// samples signed, a stereo file's two channels apart. Leaves `out` empty when
// the bank does not suit the chip or sound RAM is full.
void aica_upload(const Bank &bank, uint32_t sampleRate, AicaSound *out) {
    *out = {};
    out->voice = -1;
    if(bank.stream || !bank.pcm || bank.frames == 0 || bank.frames > kAicaMaxFrames ||
       sampleRate > 44100 * 2)
        return;
    aica_flush_freed(false);
    const uint32_t bytesPerSample = bank.bits / 8u;
    const uint32_t bytes = bank.frames * bytesPerSample;
    uint32_t addr[2] = { snd_mem_malloc(bytes + 4), 0 };
    if(addr[0] && bank.channels == 2) addr[1] = snd_mem_malloc(bytes + 4);
    if(!addr[0] || (bank.channels == 2 && !addr[1])) {
        if(addr[0]) snd_mem_free(addr[0]);
        ++s_aicaRefused;
        return;
    }
    if(bank.channels == 1) addr[1] = addr[0];
    const uint64_t started = timer_us_gettime64();
    alignas(32) static uint8_t chunk[2048];
    for(int channel = 0; channel < bank.channels; ++channel) {
        for(uint32_t done = 0; done < bytes;) {
            uint32_t n = bytes - done < sizeof(chunk) ? bytes - done : (uint32_t)sizeof(chunk);
            const uint32_t first = done / bytesPerSample;
            const uint32_t count = n / bytesPerSample;
            if(bytesPerSample == 1) {
                for(uint32_t i = 0; i < count; ++i)
                    chunk[i] = (uint8_t)(bank.pcm[(first + i) * bank.channels + channel] ^ 0x80);
            } else {
                for(uint32_t i = 0; i < count; ++i) {
                    const uint8_t *p = bank.pcm + ((size_t)(first + i) * bank.channels + channel) * 2;
                    chunk[i * 2] = p[0];
                    chunk[i * 2 + 1] = p[1];
                }
            }
            spu_memload_sq(addr[channel] + done, chunk, n);
            done += n;
        }
    }
    out->addr[0] = addr[0];
    out->addr[1] = addr[1];
    out->bytes = bytes;
    out->frames = bank.frames;
    out->rate = sampleRate;
    out->format = bytesPerSample == 1 ? 1 : 0;
    s_aicaBytes += bytes * bank.channels;
    const uint32_t took = (uint32_t)(timer_us_gettime64() - started);
    s_aicaUploadUs += took;
    if(took > s_aicaUploadMaxUs) s_aicaUploadMaxUs = took;
}

// From the stream worker: take back ended voices, and follow Game Config's
// levels and mono, the music bank and the game's sound pause.
void aica_service(void) {
    if(!s_aicaVoiceCount) return;
    const int stamp[5] = { g_optMusicVolume, g_optEffectsVolume, g_optSoundMono,
                           s_suspended ? 1 : 0, g_BgmSoundBank };
    mutex_lock(&s_lock);
    aica_retire(timer_ms_gettime64());
    if(memcmp(stamp, s_aicaStamp, sizeof(stamp)) != 0) {
        memcpy(s_aicaStamp, stamp, sizeof(stamp));
        for(int i = 0; i < s_aicaVoiceCount; ++i)
            if(s_aicaVoices[i].bank) aica_set_levels(s_aicaVoices[i]);
    }
    mutex_unlock(&s_lock);
}

void aica_start(void) {
    for(int i = 0; i < kBankCount; ++i) s_aicaSounds[i].voice = -1;
    s_aicaVoiceCount = 0;
#if RE1DC_AICA_MIX
    while(s_aicaVoiceCount < kAicaVoices) {
        const int left = snd_sfx_chn_alloc();
        if(left < 0) break;
        const int right = snd_sfx_chn_alloc();
        if(right < 0) {
            snd_sfx_chn_free(left);
            break;
        }
        AicaVoice &voice = s_aicaVoices[s_aicaVoiceCount++];
        voice = {};
        voice.channel[0] = left;
        voice.channel[1] = right;
    }
#endif
}

void *mix_callback(snd_stream_hnd_t, int requested, int *received) {
    if(!s_output || requested < 0 || requested > kStreamBytes) {
        *received = 0;
        return s_output;
    }
    const uint64_t mixStarted = timer_us_gettime64();
    memset(s_output, 0, (size_t)requested);
    const int frameCount = requested / 4; // S16 stereo
    // When a sound that ends in this request will have left the speakers:
    // its last samples enter the AICA queue now and are heard half a ring
    // later.
    const uint64_t tailDeadlineMs = timer_ms_gettime64() +
        (kStreamBytes * 1000 / (kRate * 4)) + 2;
    // A block at a time, each with s_lock taken afresh: the game thread
    // starts, stops and destroys sounds under the same lock, and should wait
    // at most one block for it, not a whole refill. The playing banks are
    // collected again for every block, since a bank may be gone by the next.
    static int32_t mix[kMixBlockFrames * 2];
    uint32_t underruns = 0;
    for(int base = 0; base < frameCount; base += kMixBlockFrames) {
        const int frames = frameCount - base < kMixBlockFrames
                         ? frameCount - base : kMixBlockFrames;
        g_Re1DcAudioPhase = 1;
        mutex_lock(&s_lock);
        g_Re1DcAudioPhase = 2;
        if(s_suspended) {
            mutex_unlock(&s_lock);
            continue;                    // s_output is already silence
        }
        Bank *playing[kBankCount - 1];
        int level[kBankCount - 1];          // the Game Config volume, 256 = full
        int playingCount = 0;
        // A bank the sound chip plays is not playing here (aica_play).
        for(int index = 1; index < kBankCount; ++index) {
            Bank &bank = s_banks[index];
            if(bank.playing && bank.pcm && bank.frames && !s_held[index]) {
                level[playingCount] = bank_level(index);
                playing[playingCount++] = &bank;
            }
        }
        // Each bank across the whole block in turn (re1dc_audio::mix_banks),
        // then the retired tails and the clamp - the same sums as adding
        // every bank sample by sample, as the PC-style loop did, in a
        // fraction of the time (audio_mix_test.cpp checks the output is
        // identical).
        bool tails = false;
        for(int index = 0; index < kRetireSlots; ++index)
            if(s_retired[index].remaining) tails = true;
        {
            memset(mix, 0, sizeof(int32_t) * 2 * (size_t)frames);
            re1dc_audio::mix_banks(playing, level, playingCount, mix, frames,
                                   tailDeadlineMs, &underruns);
            int16_t *out = s_output + base * 2;
            for(int frame = 0; frame < frames; ++frame) {
                int32_t left = mix[frame * 2];
                int32_t right = mix[frame * 2 + 1];
                // The PC engine can destroy a room's gunshot bank during the
                // scripted doorway transition. AICA already has queued audio;
                // removing the bank at an arbitrary sample creates a click.
                // Keep only its last mixed value for a short decay, with no
                // WAV or bank handle retained across the room load.
                if(tails) {
                    for(int index = 0; index < kRetireSlots; ++index) {
                        RetiredTail &tail = s_retired[index];
                        if(!tail.remaining) continue;
                        left += (int32_t)tail.left * tail.remaining / kRetireFrames;
                        right += (int32_t)tail.right * tail.remaining / kRetireFrames;
                        --tail.remaining;
                    }
                }
                out[frame * 2] = (int16_t)clamp(left, -32768, 32767);
                out[frame * 2 + 1] = (int16_t)clamp(right, -32768, 32767);
            }
        }
        mutex_unlock(&s_lock);
    }
    if(underruns) s_streamUnderrunFrames += underruns;
    mutex_lock(&s_lock);
    // The movie soundtrack plays whether or not the game's own sounds are
    // suspended - the game pauses them for the length of a movie.
    if(s_movieActive && s_movieRing) {
        uint32_t read = s_movieRead;
        const uint32_t written = s_movieWritten;
        for(int frame = 0; frame < frameCount; ++frame) {
            if(read == written) {
                // Nothing buffered. If the player is waiting on the disc for
                // more, count the silence, so the picture can wait as long.
                if(s_movieMixStarted && s_movieExpectMore)
                    s_movieStarvedFrames += (uint32_t)(frameCount - frame);
                break;
            }
            if(!s_movieMixStarted) {
                // Always frame 0 of a refill: the loop leaves at the first
                // empty read, so sound never starts part-way through one.
                s_movieMixStartMs = (uint32_t)timer_ms_gettime64();
                s_movieMixStarted = true;
            }
            const int16_t *source = s_movieRing + (size_t)(read & kMovieRingMask) * 2;
            s_output[frame * 2] = (int16_t)clamp(s_output[frame * 2] + source[0], -32768, 32767);
            s_output[frame * 2 + 1] = (int16_t)clamp(s_output[frame * 2 + 1] + source[1], -32768, 32767);
            ++read;
        }
        s_movieRead = read;
    }
    // Game Config's mono: both speakers get the two channels' mean.
    if(g_optSoundMono) {
        for(int frame = 0; frame < frameCount; ++frame) {
            const int16_t both = (int16_t)((s_output[frame * 2] + s_output[frame * 2 + 1]) / 2);
            s_output[frame * 2] = both;
            s_output[frame * 2 + 1] = both;
        }
    }
    mutex_unlock(&s_lock);
    g_Re1DcAudioPhase = 3;
    RE1DC_COUNT(RE1DC_COUNTER_MIX_US, timer_us_gettime64() - mixStarted);
    *received = frameCount * 4;
    return s_output;
}

void *stream_worker(void *) {
    while(s_running) {
        const uint64_t now = timer_ms_gettime64();
        if(s_lastPollMs) {
            const uint32_t gap = (uint32_t)(now - s_lastPollMs);
            if(gap > 40) ++s_latePolls;
            // A gap longer than half the ring lets the AICA play a stale
            // half again: the longest one seen, for the overlay.
            if(gap > g_Re1DcAudioPollMaxMs) g_Re1DcAudioPollMaxMs = gap;
        }
        s_lastPollMs = now;
        g_Re1DcAudioPhase = 4;
        if(snd_stream_poll(s_stream) < 0) ++s_pollFailures;
        g_Re1DcAudioPhase = 0;
        aica_service();
        thd_sleep(2);
    }
    return nullptr;
}

// Read up to `wanted` frames of a streamed bank from disc into its ring.
// Called with s_streamLock held and s_lock NOT held: disc reads take tens of
// milliseconds and must never block the mixer. Returns frames added.
uint32_t feed_stream(Bank &bank, uint32_t wanted, bool looping) {
    uint32_t added = 0;
    while(wanted && !bank.streamFailed) {
        uint32_t source = bank.streamWritten;
        if(source >= bank.frames) {
            if(!looping) break;          // the whole file has been fed
            source = bank.loopStart + (source - bank.frames) % (bank.frames - bank.loopStart);
        }
        uint32_t count = bank.frames - source;                 // to end of file
        const uint32_t ringIndex = bank.streamWritten & kRingMask;
        if(count > kRingFrames - ringIndex) count = kRingFrames - ringIndex;
        if(count > kFeedChunkFrames) count = kFeedChunkFrames;
        if(count > wanted) count = wanted;
        if(bank.fileFrame != source) {
            if(fs_seek(bank.file, (off_t)(bank.dataOffset +
                                          (uint64_t)source * bank.bytesPerFrame),
                       SEEK_SET) < 0) {
                bank.streamFailed = true;
                break;
            }
            bank.fileFrame = source;
        }
        if(!Re1DcReadCdBytes((int)bank.file,
                             bank.ring + (size_t)ringIndex * bank.bytesPerFrame,
                             (size_t)count * bank.bytesPerFrame)) {
            // The handle's position is unknown after a failed read.
            bank.fileFrame = UINT32_MAX;
            bank.streamFailed = true;
            printf("RE1 live audio: disc stream read failed\n");
            break;
        }
        bank.fileFrame = source + count;
        bank.streamWritten += count;     // publish to the mixer
        added += count;
        wanted -= count;
    }
    return added;
}

void *stream_feeder(void *) {
    // A refill starts when a bank drops below half and continues, a slice per
    // pass, until its ring is full again.
    static bool refilling[kBankCount];
    while(s_running) {
        for(int index = 1; index < kBankCount; ++index) {
            Bank &bank = s_banks[index];
            if(!bank.stream) {           // cheap unlocked skip
                refilling[index] = false;
                continue;
            }
            mutex_lock(&s_streamLock);
            if(bank.active && bank.stream && !bank.streamFailed) {
                // Snapshot the mixer's side; its 64-bit position is only
                // consistent under s_lock.
                mutex_lock(&s_lock);
                const uint32_t cursor = (uint32_t)(bank.positionQ16 >> 16);
                const bool looping = bank.looping;
                mutex_unlock(&s_lock);
                const uint32_t buffered = bank.streamWritten - cursor;
                const uint32_t capacity = kRingFrames - kRingGuardFrames;
                if(buffered < kRefillBelowFrames) refilling[index] = true;
                if(refilling[index] && buffered < capacity) {
                    uint32_t wanted = capacity - buffered;
                    if(wanted > kFeedSliceFrames) wanted = kFeedSliceFrames;
                    if(feed_stream(bank, wanted, looping) < wanted)
                        refilling[index] = false;   // end of file, or failed
                } else {
                    refilling[index] = false;
                }
            } else {
                refilling[index] = false;
            }
            mutex_unlock(&s_streamLock);
        }
        thd_sleep(10);
    }
    return nullptr;
}

bool start_stream(void) {
    if(s_ready) return true;
    s_output = (int16_t *)memalign(32, kStreamBytes);
    if(!s_output) return false;
    memset(s_output, 0, kStreamBytes);
    mutex_init(&s_lock, MUTEX_TYPE_NORMAL);
    mutex_init(&s_streamLock, MUTEX_TYPE_NORMAL);
    s_stream = snd_stream_alloc(mix_callback, kStreamBytes);
    if(s_stream == SND_STREAM_INVALID) {
        mutex_destroy(&s_lock);
        mutex_destroy(&s_streamLock);
        free(s_output);
        s_output = nullptr;
        return false;
    }
    aica_start();
    snd_stream_volume(s_stream, 255);
    snd_stream_queue_enable(s_stream);
    snd_stream_start(s_stream, kRate, 1);
    snd_stream_queue_go(s_stream);
    s_running = true;
    s_worker = thd_create(0, stream_worker, nullptr);
    s_feeder = s_worker ? thd_create(0, stream_feeder, nullptr) : nullptr;
    if(!s_worker || !s_feeder) {
        s_running = false;
        if(s_worker) thd_join(s_worker, nullptr);
        s_worker = nullptr;
        snd_stream_stop(s_stream);
        snd_stream_queue_disable(s_stream);
        snd_stream_destroy(s_stream);
        s_stream = SND_STREAM_INVALID;
        mutex_destroy(&s_lock);
        mutex_destroy(&s_streamLock);
        free(s_output);
        s_output = nullptr;
        return false;
    }
    s_ready = true;
    return true;
}

void stop_stream(void) {
    if(!s_ready) return;
    s_running = false;
    thd_join(s_feeder, nullptr);
    thd_join(s_worker, nullptr);
    snd_stream_stop(s_stream);
    snd_stream_queue_disable(s_stream);
    snd_stream_destroy(s_stream);
    s_stream = SND_STREAM_INVALID;
    mutex_destroy(&s_lock);
    mutex_destroy(&s_streamLock);
    free(s_output);
    s_output = nullptr;
    s_ready = false;
    printf("RE1 live audio: %lu stream errors, %lu late polls, "
           "%lu disc-stream underrun frames\n",
           (unsigned long)s_pollFailures, (unsigned long)s_latePolls,
           (unsigned long)s_streamUnderrunFrames);
}

bool valid_bank(int bank) { return bank > 0 && bank < kBankCount; }
void lock_banks(void) { if(s_ready) mutex_lock(&s_lock); }
void unlock_banks(void) { if(s_ready) mutex_unlock(&s_lock); }
void lock_streams(void) { if(s_ready) mutex_lock(&s_streamLock); }
void unlock_streams(void) { if(s_ready) mutex_unlock(&s_streamLock); }

struct WavFormat {
    uint16_t format, channels, bits;
    uint32_t sampleRate;
    size_t dataOffset, dataBytes;
    uint32_t loopStart;             // a `smpl` chunk's first loop start, in frames
};

// Walk the RIFF chunks in `bytes` (which may be only the start of the file).
// `fileSize` bounds the data chunk, whose payload need not be in `bytes`.
bool parse_wav(const uint8_t *wav, size_t bytes, size_t fileSize,
               WavFormat *out) {
    memset(out, 0, sizeof(*out));
    if(bytes < 44 || memcmp(wav, "RIFF", 4) || memcmp(wav + 8, "WAVE", 4))
        return false;
    for(size_t offset = 12; offset + 8 <= bytes;) {
        const uint32_t chunkSize = read32(wav + offset + 4);
        const size_t data = offset + 8;
        if(memcmp(wav + offset, "data", 4) == 0) {
            if(data > fileSize) return false;
            out->dataOffset = data;
            out->dataBytes = chunkSize > fileSize - data ? fileSize - data
                                                         : chunkSize;
            break;                       // nothing this backend needs follows
        }
        if(chunkSize > fileSize - data) return false;
        if(memcmp(wav + offset, "fmt ", 4) == 0 && chunkSize >= 16 &&
           data + 16 <= bytes) {
            out->format = read16(wav + data);
            out->channels = read16(wav + data + 2);
            out->sampleRate = read32(wav + data + 4);
            out->bits = read16(wav + data + 14);
        }
        // A sampler chunk before the data: a track with an introduction
        // repeats from its loop's start (the port's own sat_*.wav). None of
        // the game's files has one.
        if(memcmp(wav + offset, "smpl", 4) == 0 && chunkSize >= 60 &&
           data + 60 <= bytes && read32(wav + data + 28) >= 1)
            out->loopStart = read32(wav + data + 36 + 8);
        offset = data + chunkSize + (chunkSize & 1u);
    }
    return out->format == 1 && (out->channels == 1 || out->channels == 2) &&
           (out->bits == 8 || out->bits == 16) && out->sampleRate != 0 &&
           out->dataOffset != 0 && out->dataBytes != 0;
}

// Fill in everything a bank needs except its handle. Returns false (leaving
// nothing allocated or open) if the file is missing or not playable.
bool load_bank(const char *path, Bank *bank, uint32_t *sampleRate) {
    memset(bank, 0, sizeof(*bank));
    bank->file = FILEHND_INVALID;
    WavFormat wav;

#if RE1DC_AUDIO_STREAM_THRESHOLD > 0
    // Large files: read the header only, keep the file open, stream the rest.
    file_t file = fs_open(path, O_RDONLY);
    if(file == FILEHND_INVALID) return false;
    const size_t fileSize = fs_total(file);
    if(fileSize != (size_t)-1 &&
       fileSize > (size_t)RE1DC_AUDIO_STREAM_THRESHOLD + kWavHeaderProbe) {
        uint8_t header[kWavHeaderProbe];
        uint8_t *ring = nullptr;
        if(Re1DcReadCdBytes((int)file, header, sizeof(header)) &&
           parse_wav(header, sizeof(header), fileSize, &wav) &&
           wav.dataBytes > (size_t)RE1DC_AUDIO_STREAM_THRESHOLD) {
            const uint32_t bytesPerFrame = wav.channels * (wav.bits / 8u);
            ring = (uint8_t *)malloc((size_t)kRingFrames * bytesPerFrame);
            if(ring) {
                bank->stream = true;
                bank->file = file;
                bank->ring = ring;
                bank->pcm = ring;
                bank->dataOffset = (uint32_t)wav.dataOffset;
                bank->bytesPerFrame = bytesPerFrame;
                bank->pcmBytes = wav.dataBytes;
                bank->frames = (uint32_t)(wav.dataBytes / bytesPerFrame);
                bank->fileFrame = UINT32_MAX;       // force the first seek
                bank->loopStart = wav.loopStart < bank->frames ? wav.loopStart : 0;
                feed_stream(*bank, kPrefillFrames, false);
                if(bank->streamFailed || bank->frames == 0) {
                    free(ring);
                    fs_close(file);
                    memset(bank, 0, sizeof(*bank));
                    bank->file = FILEHND_INVALID;
                    return false;
                }
            }
        }
        if(!ring) {
            // Unusual header or no memory for a ring: fall through and try
            // the whole-file path, which reports its own failure.
            fs_close(file);
        }
    } else {
        fs_close(file);
    }
#endif

    if(!bank->stream) {
        size_t size = 0;
        uint8_t *bytes = (uint8_t *)plat_file_read_all(path, &size);
        if(!bytes) return false;
        if(!parse_wav(bytes, size, size, &wav)) {
            printf("RE1 live audio: unsupported WAV %s\n", path);
            free(bytes);
            return false;
        }
        bank->wav = bytes;
        bank->pcm = bytes + wav.dataOffset;
        bank->pcmBytes = wav.dataBytes;
        bank->bytesPerFrame = wav.channels * (wav.bits / 8u);
        bank->frames = (uint32_t)(wav.dataBytes / bank->bytesPerFrame);
    }

    const uint64_t step = ((uint64_t)wav.sampleRate << 16) / kRate;
    if(bank->frames == 0 || step == 0 || step > UINT32_MAX) {
        printf("RE1 live audio: WAV exceeds bank cursor range %s\n", path);
        if(bank->stream) fs_close(bank->file);
        free(bank->ring);
        free(bank->wav);
        memset(bank, 0, sizeof(*bank));
        bank->file = FILEHND_INVALID;
        return false;
    }
    bank->stepQ16 = (uint32_t)step;
    bank->baseStepQ16 = (uint32_t)step;
    *sampleRate = wav.sampleRate;
    bank->channels = (uint8_t)wav.channels;
    bank->bits = (uint8_t)wav.bits;
    bank->volume = -1;
    bank->pan = 400;
    update_gain(*bank);
    return true;
}

// Release what load_bank acquired. The bank must already be out of s_banks
// (or never in it), so neither the mixer nor the feeder can reach it.
void release_bank_storage(Bank &bank) {
    if(bank.stream && bank.file != FILEHND_INVALID) fs_close(bank.file);
    free(bank.ring);
    free(bank.wav);
}
}

// Frames of silence inserted because a disc-streamed sound's data had not
// arrived in time. Non-zero means the drive could not keep up.
uint32_t Re1DcAudioStreamUnderrunFrames(void) { return s_streamUnderrunFrames; }
uint32_t Re1DcAudioStreamedBanks(void) { return s_streamedBanks; }
uint32_t Re1DcAudioLatePolls(void) { return s_latePolls; }
// The sound chip's share (RE1DC_AICA_MIX): sounds started there and in the
// mixer for want of a channel, sound RAM in use, sounds refused it, and the
// time spent copying samples there (ms in all, the longest single copy in us).
void Re1DcAudioAicaStats(uint32_t out[6]) {
    out[0] = s_aicaPlays;
    out[1] = s_aicaMixed;
    out[2] = s_aicaBytes;
    out[3] = s_aicaRefused;
    out[4] = (uint32_t)(s_aicaUploadUs / 1000);
    out[5] = s_aicaUploadMaxUs;
}

DirectSound::DirectSound(HWND) {
    memset(this, 0, sizeof(*this));
    *(int *)((BYTE *)this + 0x10) = 1; // SoundApi's original readiness check
    m_bInitialized = 1;
}
void DirectSound::compact(void) {
    // Unlike DirectSound's fixed sound heap, these banks own ordinary main-RAM
    // allocations; there is no device heap to compact or restore.
}
#ifdef RE1DC_DIRECT_OPENING_TEST
// Port addition: REBIRTH MODE's gramophone (RebirthPuzzle.cpp) plays its
// song faster or slower as the record is turned, as the DS does: `percent`
// of the sound's own rate (100 as recorded). The mixer's banks only; a bank
// on the sound chip (the chip mix, off by default) keeps its rate.
void Re1DcSoundRate(int bank, int percent) {
    if(!valid_bank(bank) || percent <= 0) return;
    lock_banks();
    Bank &b = s_banks[bank];
    if(b.baseStepQ16) b.stepQ16 = (uint32_t)((uint64_t)b.baseStepQ16 * (uint32_t)percent / 100u);
    unlock_banks();
}
#endif

int DirectSound::GetStatus(int bank) {
    if(!valid_bank(bank)) return 0;
    lock_banks();
    const Bank &b = s_banks[bank];
    int status = !b.stopping &&
                 (b.playing || timer_ms_gettime64() < b.tailDeadlineMs) ? 1 : 0;
    if(aica_playing(bank)) status = 1;
    unlock_banks();
    return status;
}
// The game silences its sounds while a movie plays. The mixer holds every
// bank where it was; the chip's channels play on, silenced (aica_service).
void DirectSound::Release(void) { s_suspended = true; }
void Re1DcAudioHold(bool hold) {
    lock_banks();
    for(int index = 1; index < kBankCount; ++index) {
        s_held[index] = hold && s_banks[index].playing;
        if(hold && s_held[index]) aica_stop(index);
    }
    unlock_banks();
}
// EXIT GAME from the pause: the held banks are stopped where they are, not
// resumed, so nothing of the game is heard on the way to the title.
void Re1DcAudioDropHeld(void) {
    lock_banks();
    for(int index = 1; index < kBankCount; ++index) {
        if(s_held[index]) s_banks[index].playing = false;
        s_held[index] = false;
    }
    unlock_banks();
}
void DirectSound::Reload(void) { s_suspended = false; }
void DirectSound::DestroySound(int bank) {
    if(!valid_bank(bank)) return;
    // For a streamed bank, the stream lock first: it waits out a disc read
    // in progress, after which the feeder cannot touch the bank again. Only
    // the game thread creates or destroys banks, so this unlocked look at an
    // immutable field is safe, and ordinary sounds never wait on the disc.
    const bool streamed = s_banks[bank].stream;
    if(streamed) lock_streams();
    lock_banks();
    const Bank old = s_banks[bank];
    if(old.playing && (old.lastLeft || old.lastRight)) {
        for(int index = 0; index < kRetireSlots; ++index) {
            RetiredTail &tail = s_retired[index];
            if(tail.remaining) continue;
            tail.left = old.lastLeft;
            tail.right = old.lastRight;
            tail.remaining = kRetireFrames;
            break;
        }
    }
    s_banks[bank] = {};
    aica_release(bank);
    unlock_banks();
    if(streamed) unlock_streams();
    if(old.active) {
        Bank storage = old;
        release_bank_storage(storage);
    }
}
void DirectSound::StopSound(int bank) {
    if(!valid_bank(bank)) return;
    lock_banks();
    if(s_banks[bank].playing) s_banks[bank].stopping = true;
    s_banks[bank].tailDeadlineMs = 0;
    aica_stop(bank);
    unlock_banks();
}
void DirectSound::PlaySound(int bank, unsigned int slot) {
    if(!valid_bank(bank)) return;
    const bool streamed = s_banks[bank].stream;   // see DestroySound
    if(streamed) lock_streams();
    lock_banks();
    Bank &b = s_banks[bank];
    if(b.active) {
        // The ring holds the last kRingFrames fed, so it still starts at the
        // file's first frame only while no more than that has been fed.
        // Otherwise rewind: the mixer holds silence for the few milliseconds
        // the feeder needs to bring the start of the file back.
        if(b.stream && !b.streamFailed && b.streamWritten > kRingFrames) {
            b.streamWritten = 0;
        }
        b.positionQ16 = 0;
        b.tailDeadlineMs = 0;
        b.envelope = 0;
        b.looping = slot != 0;
        b.stopping = false;
        b.playing = true;
        s_held[bank] = false;           // started afresh: heard, even under the pause
        if(aica_play(bank, b.looping)) {
            b.playing = false;          // the chip has it, not the mixer
        } else {
            aica_stop(bank);            // the mixer has it: not on two
        }
    }
    unlock_banks();
    if(streamed) unlock_streams();
}
void DirectSound::SetVol(int bank, int volume) {
    if(!valid_bank(bank)) return;
    lock_banks();
    s_banks[bank].volume = clamp(volume, -9999, -1);
    update_gain(s_banks[bank]);
    if(s_aicaSounds[bank].voice >= 0) aica_set_levels(s_aicaVoices[s_aicaSounds[bank].voice]);
    unlock_banks();
}
void DirectSound::SetPan(int bank, int pan) {
    if(!valid_bank(bank)) return;
    lock_banks();
    s_banks[bank].pan = clamp(pan, -10000, 10000);
    update_gain(s_banks[bank]);
    if(s_aicaSounds[bank].voice >= 0) aica_set_levels(s_aicaVoices[s_aicaSounds[bank].voice]);
    unlock_banks();
}
int DirectSound::GetVol(int bank) {
    if(!valid_bank(bank)) return 0;
    lock_banks();
    int result = s_banks[bank].volume;
    unlock_banks();
    return result;
}
int DirectSound::CreateSound(const char *name) {
    if(!name) return 0;
    char assetPath[260], normalized[512];
    const char *remapped = ResolveAssetRoot(name, assetPath,
                                           sizeof(assetPath));
    const char *path = plat_normalize_path(remapped, normalized,
                                           sizeof(normalized));
    Bank loaded;
    uint32_t sampleRate = 0;
    if(!load_bank(path, &loaded, &sampleRate)) return 0;
    AicaSound onChip;
    if(s_aicaVoiceCount) {
        aica_upload(loaded, sampleRate, &onChip);
    } else {
        onChip = {};
        onChip.voice = -1;
    }

    if(loaded.stream) lock_streams();
    lock_banks();
    int handle = 0;
    for(int i = 1; i < kBankCount; ++i) {
        if(!s_banks[i].active) { handle = i; break; }
    }
    if(handle) {
        loaded.active = true;
        s_banks[handle] = loaded;
        s_aicaSounds[handle] = onChip;
        if(loaded.stream) ++s_streamedBanks;
    } else {
        s_aicaSounds[0] = onChip;       // never played: freed at once
        aica_release(0);
    }
    unlock_banks();
    if(loaded.stream) unlock_streams();
    if(!handle) release_bank_storage(loaded);
    return handle;
}
// ---------------------------------------------------------------------------
// Movie soundtrack, for video_kos.cpp. Frames are 22.05 kHz stereo S16.
// ---------------------------------------------------------------------------
int Re1DcMovieAudioRate(void) { return kRate; }

// Empty the buffer and start mixing it. False if there is no audio at all.
bool Re1DcMovieAudioBegin(void) {
    if(!s_ready) return false;
    lock_banks();
    if(!s_movieRing)
        s_movieRing = (int16_t *)malloc((size_t)kMovieRingFrames * 2 * sizeof(int16_t));
    s_movieWritten = s_movieRead = 0;
    s_movieStarvedFrames = 0;
    s_movieExpectMore = false;
    s_movieMixStarted = false;
    s_movieActive = s_movieRing != nullptr;
    unlock_banks();
    return s_movieActive;
}

// The time (timer_ms_gettime64, low word) at which the first frame written
// since Re1DcMovieAudioBegin reaches the speakers. False until the mixer has
// taken it. Sound written after it follows without a gap, apart from the
// silences Re1DcMovieAudioStarvedFrames counts.
bool Re1DcMovieAudioHeardAtMs(uint32_t *ms) {
    if(!s_movieActive || !s_movieMixStarted) return false;
    *ms = s_movieMixStartMs + kStreamLatencyMs;
    return true;
}

uint32_t Re1DcMovieAudioSpace(void) {
    if(!s_movieActive) return 0;
    return kMovieRingFrames - (s_movieWritten - s_movieRead);
}

uint32_t Re1DcMovieAudioQueued(void) {
    return s_movieActive ? s_movieWritten - s_movieRead : 0;
}

// The caller must not write more than Re1DcMovieAudioSpace() frames.
void Re1DcMovieAudioWrite(const int16_t *frames, uint32_t count) {
    if(!s_movieActive || !frames) return;
    uint32_t written = s_movieWritten;
    while(count) {
        const uint32_t index = written & kMovieRingMask;
        uint32_t run = kMovieRingFrames - index;
        if(run > count) run = count;
        memcpy(s_movieRing + (size_t)index * 2, frames, (size_t)run * 2 * sizeof(int16_t));
        frames += (size_t)run * 2;
        written += run;
        count -= run;
    }
    s_movieWritten = written;
}

// True while the player is reading the file. An empty buffer then means the
// disc is behind; at any other time it means the soundtrack has ended.
void Re1DcMovieAudioExpectMore(bool more) { s_movieExpectMore = more; }

// Frames of silence played because the disc had not delivered the sound.
uint32_t Re1DcMovieAudioStarvedFrames(void) { return s_movieStarvedFrames; }

void Re1DcMovieAudioEnd(void) {
    if(!s_ready) return;
    lock_banks();
    s_movieActive = false;
    free(s_movieRing);
    s_movieRing = nullptr;
    s_movieWritten = s_movieRead = 0;
    unlock_banks();
}

void DirectSound::ErrorRoutine(int code) {
    printf("RE1 live audio error: %d\n", code);
}

void InitializeSoundSystem(void) {
    if(g_pDirectSound) return;
    if(!start_stream()) {
        printf("RE1 live audio: unable to start AICA stream\n");
        return;
    }
    g_pDirectSound = new DirectSound(nullptr);
    g_SoundManager = (void *)g_pDirectSound;
}
void CleanupSoundManagerResources(void) {
    if(!g_pDirectSound) return;
    for(int i = 1; i < kBankCount; ++i) aica_release(i);
    aica_flush_freed(true);
    for(int i = 0; i < s_aicaVoiceCount; ++i) {
        snd_sfx_chn_free(s_aicaVoices[i].channel[0]);
        snd_sfx_chn_free(s_aicaVoices[i].channel[1]);
    }
    s_aicaVoiceCount = 0;
    stop_stream();
    for(int i = 1; i < kBankCount; ++i) {
        if(s_banks[i].active) release_bank_storage(s_banks[i]);
        s_banks[i] = {};
    }
    delete g_pDirectSound;
    g_pDirectSound = nullptr;
    g_SoundManager = nullptr;
}
