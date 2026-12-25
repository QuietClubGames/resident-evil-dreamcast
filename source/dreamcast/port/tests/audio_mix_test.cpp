// Host test for audio_mix.cpp: the reorganised mixer must produce exactly the
// output of the original sample-at-a-time loop (kept below, verbatim apart
// from taking its time and underrun counter as parameters), and leave every
// bank in exactly the same state, over many random situations: mono and
// stereo, 8 and 16 bit, several rates, looping, fading in and out, sounds
// ending part-way through a request, disc-streamed sounds catching up,
// running dry and failing.
//
// Build and run natively:
//
//   g++ -std=gnu++17 -O2 -o /tmp/audio_mix_test
//       dreamcast/port/tests/audio_mix_test.cpp dreamcast/port/audio_mix.cpp
//   /tmp/audio_mix_test
#include "../audio_mix.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

using namespace re1dc_audio;

namespace {

// ---- The original mixer (audio_kos.cpp before the change) -------------------
int32_t sample(const Bank &bank, uint32_t frame, int channel) {
    if(bank.stream) frame &= kRingMask;
    const size_t index = (size_t)frame * bank.channels + channel;
    if(bank.bits == 8) return ((int32_t)bank.pcm[index] - 128) << 8;
    return (int16_t)(uint16_t)(bank.pcm[index * 2] | (bank.pcm[index * 2 + 1] << 8));
}
void clear_playback(Bank &bank) {
    bank.playing = false;
    bank.looping = false;
    bank.stopping = false;
    bank.positionQ16 = 0;
    bank.envelope = 0;
}
void reference_mix(Bank **playing, const int *level, int playingCount,
                   int32_t *mix, int frameCount, uint64_t tailDeadlineMs,
                   uint32_t *underrunFrames) {
    for(int frame = 0; frame < frameCount; ++frame) {
        int32_t left = 0;
        int32_t right = 0;
        for(int index = 0; index < playingCount; ++index) {
            Bank &bank = *playing[index];
            if(!bank.playing) continue;
            uint32_t cursor = (uint32_t)(bank.positionQ16 >> 16);
            const bool ended = bank.stream
                ? (!bank.looping || bank.streamFailed) &&
                  cursor >= (bank.streamFailed ? bank.streamWritten
                                               : bank.frames)
                : cursor >= bank.frames;
            if(ended) {
                if(bank.looping && !bank.stream) {
                    bank.positionQ16 %= (uint64_t)bank.frames << 16;
                    cursor = (uint32_t)(bank.positionQ16 >> 16);
                } else {
                    bank.tailDeadlineMs = tailDeadlineMs;
                    clear_playback(bank);
                    continue;
                }
            }
            if(bank.stream &&
               (int32_t)(bank.streamWritten - cursor) <= 0) {
                ++*underrunFrames;
                continue;
            }
            if(bank.stopping) {
                if(bank.envelope > 0) --bank.envelope;
                if(bank.envelope == 0) {
                    clear_playback(bank);
                    continue;
                }
            } else if(bank.envelope < kRampFrames) {
                ++bank.envelope;
            }
            int envelope = bank.envelope;
            if(!bank.looping) {
                const uint32_t remaining = bank.frames - cursor;
                if(remaining < (uint32_t)envelope) envelope = (int)remaining;
            }
            int32_t sl = sample(bank, cursor, 0);
            int32_t sr = bank.channels == 1 ? sl : sample(bank, cursor, 1);
            bank.lastLeft = (int16_t)(sl * bank.gainLeft / 32767 * envelope / kRampFrames *
                                      level[index] / 256);
            bank.lastRight = (int16_t)(sr * bank.gainRight / 32767 * envelope / kRampFrames *
                                       level[index] / 256);
            left += bank.lastLeft;
            right += bank.lastRight;
            bank.positionQ16 += bank.stepQ16;
        }
        mix[frame * 2] += left;
        mix[frame * 2 + 1] += right;
    }
}

// ---- Random situations --------------------------------------------------------
uint32_t s_seed = 12345;
uint32_t rnd() { s_seed ^= s_seed << 13; s_seed ^= s_seed >> 17; s_seed ^= s_seed << 5; return s_seed; }
uint32_t rnd(uint32_t n) { return n ? rnd() % n : 0; }

struct Owned {
    std::vector<uint8_t> data;
};

void make_bank(Bank &b, Owned &o) {
    memset((void *)&b, 0, sizeof(b));
    b.channels = (uint8_t)(1 + rnd(2));
    b.bits = rnd(2) ? 8 : 16;
    b.stream = rnd(4) == 0;
    const uint32_t bytesPerFrame = b.channels * (b.bits / 8u);
    b.frames = b.stream ? 1000 + rnd(200000) : 1 + rnd(rnd(3) ? 300 : 20000);
    const uint32_t held = b.stream ? kRingFrames : b.frames;
    o.data.resize((size_t)held * bytesPerFrame);
    for(auto &byte : o.data) byte = (uint8_t)rnd();
    b.pcm = o.data.data();
    static const uint32_t steps[] = { 65536, 32768, 131072, 142663, 30000, 65535, 65537 };
    b.stepQ16 = steps[rnd(7)];
    b.gainLeft = (int16_t)rnd(32768);
    b.gainRight = (int16_t)rnd(32768);
    b.playing = rnd(8) != 0;
    b.looping = rnd(2);
    b.stopping = rnd(5) == 0;
    b.envelope = rnd(3) ? kRampFrames : (int)rnd(kRampFrames + 1);
    uint32_t cursor = rnd(4) == 0 ? (b.frames > 50 ? b.frames - rnd(50) : 0) : rnd(b.frames);
    if(b.stream && rnd(3) == 0) cursor = b.frames * (1 + rnd(3)) + rnd(b.frames);  // looped round
    b.positionQ16 = ((uint64_t)cursor << 16) | rnd(65536);
    if(b.stream) {
        b.streamFailed = rnd(6) == 0;
        b.streamWritten = cursor + rnd(6000) - 1000;    // sometimes behind the mixer
    }
    b.lastLeft = (int16_t)rnd();
    b.lastRight = (int16_t)rnd();
    b.tailDeadlineMs = rnd(1000);
}

bool same_state(const Bank &a, const Bank &b) {
    return a.positionQ16 == b.positionQ16 && a.envelope == b.envelope &&
           a.playing == b.playing && a.looping == b.looping &&
           a.stopping == b.stopping && a.lastLeft == b.lastLeft &&
           a.lastRight == b.lastRight && a.tailDeadlineMs == b.tailDeadlineMs;
}

}  // namespace

int main() {
    const int kScenarios = 20000;
    long samples = 0;
    for(int scenario = 0; scenario < kScenarios; ++scenario) {
        const int count = 1 + (int)rnd(10);
        std::vector<Bank> oldBanks(count), newBanks(count);
        std::vector<Owned> owned(count);
        std::vector<Bank *> oldList(count), newList(count);
        std::vector<int> level(count);
        static const int kLevel[11] = { 0, 12, 16, 23, 32, 45, 64, 91, 128, 181, 256 };
        for(int i = 0; i < count; ++i) {
            make_bank(oldBanks[i], owned[i]);
            memcpy((void *)&newBanks[i], (const void *)&oldBanks[i], sizeof(Bank));
            oldList[i] = &oldBanks[i];
            newList[i] = &newBanks[i];
            level[i] = kLevel[rnd(11)];
        }
        // Several requests in a row, each split into blocks as audio_kos does.
        for(int request = 0; request < 3; ++request) {
            const int frames = 1 + (int)rnd(4096);
            const uint64_t deadline = 5000 + rnd(100000);
            std::vector<int32_t> oldMix(frames * 2, 0), newMix(frames * 2, 0);
            uint32_t oldUnder = 0, newUnder = 0;
            reference_mix(oldList.data(), level.data(), count, oldMix.data(),
                          frames, deadline, &oldUnder);
            const int block = 1 + (int)rnd(600);
            for(int base = 0; base < frames; base += block) {
                const int n = frames - base < block ? frames - base : block;
                mix_banks(newList.data(), level.data(), count,
                          newMix.data() + base * 2, n, deadline, &newUnder);
            }
            if(oldMix != newMix) {
                for(int f = 0; f < frames * 2; ++f)
                    if(oldMix[f] != newMix[f]) {
                        printf("FAIL scenario %d request %d: sample %d is %d, expected %d\n",
                               scenario, request, f, newMix[f], oldMix[f]);
                        return 1;
                    }
            }
            if(oldUnder != newUnder) {
                printf("FAIL scenario %d request %d: underruns %u, expected %u\n",
                       scenario, request, newUnder, oldUnder);
                return 1;
            }
            for(int i = 0; i < count; ++i)
                if(!same_state(oldBanks[i], newBanks[i])) {
                    printf("FAIL scenario %d request %d: bank %d state differs\n",
                           scenario, request, i);
                    return 1;
                }
            samples += frames * 2;
            // The feeder catches up between requests on some streams.
            for(int i = 0; i < count; ++i)
                if(oldBanks[i].stream && rnd(2)) {
                    const uint32_t more = rnd(5000);
                    oldBanks[i].streamWritten += more;
                    newBanks[i].streamWritten += more;
                }
        }
    }
    printf("audio mix: %d scenarios, %ld samples identical\n", kScenarios, samples);
    return 0;
}
