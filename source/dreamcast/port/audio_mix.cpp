// audio_mix.cpp - see audio_mix.h.
#include "audio_mix.h"

namespace re1dc_audio {

namespace {

inline void clear_playback(Bank &bank) {
    bank.playing = false;
    bank.looping = false;
    bank.stopping = false;
    bank.positionQ16 = 0;
    bank.envelope = 0;
}

// One bank over `frames` frames. Everything the loop reads or writes is held
// in locals: writing the mix through a pointer would otherwise make the
// compiler reload every field of the bank after each sample (the build does
// not assume strict aliasing).
template<int Channels, int Bits>
void mix_bank(Bank &bank, int level, int32_t *mix, int frames,
              uint64_t tailDeadlineMs, uint32_t *underrunFrames) {
    // The position as a whole frame and a 16-bit fraction - the same value as
    // positionQ16, kept in two 32-bit words instead of one 64-bit one.
    uint32_t cursor = (uint32_t)(bank.positionQ16 >> 16);
    uint32_t fraction = (uint32_t)(bank.positionQ16 & 0xFFFFu);
    const uint32_t step = bank.stepQ16;
    const uint8_t *const pcm = bank.pcm;
    const uint32_t length = bank.frames;
    const bool stream = bank.stream;
    const bool looping = bank.looping;
    const bool failed = bank.streamFailed;
    const bool stopping = bank.stopping;
    // The feeder may publish more while this runs; what it had published when
    // the bank's turn came is what is played.
    const uint32_t written = stream ? bank.streamWritten : 0;
    const uint32_t endFrame = stream ? (failed ? written : length) : length;
    const bool canEnd = !stream || !looping || failed;
    const int32_t gainLeft = bank.gainLeft;
    const int32_t gainRight = bank.gainRight;
    int envelope = bank.envelope;
    int16_t lastLeft = bank.lastLeft;
    int16_t lastRight = bank.lastRight;
    uint32_t underruns = 0;
    bool ended = false;

    for(int frame = 0; frame < frames; ++frame) {
        if(canEnd && cursor >= endFrame) {
            if(looping && !stream) {
                cursor %= length;
            } else {
                // The last samples have entered the AICA queue but have not
                // left the speakers yet: the game's waits must see the sound
                // as playing until they have.
                bank.tailDeadlineMs = tailDeadlineMs;
                ended = true;
                break;
            }
        }
        // A streamed bank the disc has not caught up with holds its position
        // (and its envelope) and contributes silence.
        if(stream && (int32_t)(written - cursor) <= 0) {
            ++underruns;
            continue;
        }
        if(stopping) {
            if(envelope > 0) --envelope;
            if(envelope == 0) { ended = true; break; }
        } else if(envelope < kRampFrames) {
            ++envelope;
        }
        int scale = envelope;
        if(!looping) {
            const uint32_t remaining = length - cursor;
            if(remaining < (uint32_t)scale) scale = (int)remaining;
        }
        const uint32_t at = stream ? (cursor & kRingMask) : cursor;
        int32_t sl, sr;
        if(Bits == 8) {
            sl = ((int32_t)pcm[at * Channels] - 128) << 8;
            sr = Channels == 1 ? sl : ((int32_t)pcm[at * Channels + 1] - 128) << 8;
        } else {
            const uint8_t *p = pcm + (size_t)at * Channels * 2;
            sl = (int16_t)(uint16_t)(p[0] | (p[1] << 8));
            sr = Channels == 1 ? sl : (int16_t)(uint16_t)(p[2] | (p[3] << 8));
        }
        // sl * gain / 32767 * scale / kRampFrames * level / 256, evaluated
        // left to right as the original wrote it. Once a sound is fully
        // faded in, scale is kRampFrames and the middle step gives back
        // exactly what it was given (|v| <= 32768, so v * 96 / 96 == v), so
        // it is skipped there.
        int32_t vl = sl * gainLeft / 32767;
        int32_t vr = sr * gainRight / 32767;
        if(scale != kRampFrames) {
            vl = vl * scale / kRampFrames;
            vr = vr * scale / kRampFrames;
        }
        lastLeft = (int16_t)(vl * level / 256);
        lastRight = (int16_t)(vr * level / 256);
        mix[frame * 2] += lastLeft;
        mix[frame * 2 + 1] += lastRight;
        fraction += step;
        cursor += fraction >> 16;
        fraction &= 0xFFFFu;
    }

    if(ended) {
        clear_playback(bank);
    } else {
        bank.positionQ16 = ((uint64_t)cursor << 16) | fraction;
        bank.envelope = envelope;
    }
    bank.lastLeft = lastLeft;
    bank.lastRight = lastRight;
    *underrunFrames += underruns;
}

}  // namespace

void mix_banks(Bank *const *playing, const int *level, int count,
               int32_t *mix, int frames, uint64_t tailDeadlineMs,
               uint32_t *underrunFrames) {
    for(int index = 0; index < count; ++index) {
        Bank &bank = *playing[index];
        if(!bank.playing) continue;
        if(bank.channels == 1) {
            if(bank.bits == 8)
                mix_bank<1, 8>(bank, level[index], mix, frames, tailDeadlineMs, underrunFrames);
            else
                mix_bank<1, 16>(bank, level[index], mix, frames, tailDeadlineMs, underrunFrames);
        } else {
            if(bank.bits == 8)
                mix_bank<2, 8>(bank, level[index], mix, frames, tailDeadlineMs, underrunFrames);
            else
                mix_bank<2, 16>(bank, level[index], mix, frames, tailDeadlineMs, underrunFrames);
        }
    }
}

}  // namespace re1dc_audio
