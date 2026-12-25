// audio_mix.h - the sound mixer's arithmetic, apart from KOS so that it can be
// built and checked on a PC (dreamcast/port/tests/audio_mix_test.cpp).
//
// Every sound the game plays is a Bank. audio_kos.cpp owns them, loads them,
// feeds the disc-streamed ones and hands the playing ones to mix_banks each
// time KOS asks for more audio.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace re1dc_audio {

constexpr int kRate = 22050;
constexpr int kRampFrames = 96;         // fade in and out over this many frames
// Disc-streamed banks: source frames held in RAM. A power of two so the
// mixer can mask instead of divide. About 3 s of 22.05 kHz audio.
constexpr uint32_t kRingFrames = 65536;
constexpr uint32_t kRingMask = kRingFrames - 1;

struct Bank {
    uint8_t *wav;
    const uint8_t *pcm;
    size_t pcmBytes;
    uint32_t frames;
    uint64_t positionQ16;
    uint64_t tailDeadlineMs;
    uint32_t stepQ16;
    uint32_t baseStepQ16;       // stepQ16 as loaded (Re1DcSoundRate scales from it)
    int16_t gainLeft;
    int16_t gainRight;
    int envelope;
    int volume;
    int pan;
    uint8_t channels;
    uint8_t bits;
    bool active;
    bool playing;
    bool looping;
    bool stopping;
    int16_t lastLeft;
    int16_t lastRight;
    // Disc streaming (stream == true): `pcm` points at `ring`, which holds
    // source frames [streamWritten - kRingFrames, streamWritten) at index
    // (frame & kRingMask). For a streamed bank the mixer's frame position
    // counts up without wrapping; when looping, the file position is that
    // count until `frames`, then goes round from `loopStart` to `frames`.
    bool stream;
    bool streamFailed;          // a disc read failed: play out and stop
    int file;                   // KOS file_t
    uint8_t *ring;
    uint32_t dataOffset;        // file offset of the first PCM byte
    uint32_t bytesPerFrame;
    volatile uint32_t streamWritten;  // frames fed so far (advanced only by the feeder)
    uint32_t fileFrame;         // frame the file handle is positioned at
    uint32_t loopStart;         // looping: the frame each repeat starts from (a
                                // `smpl` chunk's loop; 0, the whole file, without one)
};

// Add `count` playing banks into `mix`, interleaved left/right, `frames`
// frames long (accumulated, not clamped). `level[i]` is bank i's Game Config
// volume, 256 = full. A bank that ends gets `tailDeadlineMs` as the moment
// its last samples will have left the speakers. Frames a disc-streamed bank
// spends waiting for the disc are added to `*underrunFrames`.
//
// The arithmetic per sample is the original mixer's, operation for operation,
// so the output is identical; it is organised a bank at a time with the
// bank's state in registers, rather than a sample at a time across banks.
void mix_banks(Bank *const *playing, const int *level, int count,
               int32_t *mix, int frames, uint64_t tailDeadlineMs,
               uint32_t *underrunFrames);

}  // namespace re1dc_audio
