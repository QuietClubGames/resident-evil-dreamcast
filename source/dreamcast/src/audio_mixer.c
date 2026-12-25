#include "audio_mixer.h"

#include <kos.h>
#include <dc/sound/stream.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MIX_RATE 22050
/* KOS fills the whole AICA ring before playback. At 22050 Hz mono, 4 KiB
   bounds a newly queued cue's latency to about 93 ms; the old 32 KiB ring
   could put speech nearly three quarters of a second behind the event. */
#define MIX_BUFFER_BYTES 4096
#define RAMP_SAMPLES 128
#define REFILL_DEADLINE_MS (MIX_BUFFER_BYTES * 1000 / (MIX_RATE * 2) / 2)
#define OUTPUT_DRAIN_MS (MIX_BUFFER_BYTES * 1000 / (MIX_RATE * 2) + 1)

struct audio_clip {
    int16_t *samples;
    size_t count;
};

typedef struct {
    const audio_clip_t *clip;
    size_t position;
    int gain;
    int stopping;
    uint64_t tail_deadline_ms;
} mix_bus_t;

static struct {
    snd_stream_hnd_t handle;
    int16_t *output;
    mutex_t lock;
    mix_bus_t buses[AUDIO_BUS_COUNT];
    kthread_t *worker;
    volatile int running;
    uint32_t polls;
    uint32_t failures;
    uint32_t callbacks;
    uint32_t max_gap_ms;
    uint32_t refill_risks;
    uint32_t max_callback_gap_ms;
    uint32_t callback_risks;
    uint64_t last_poll_ms;
    uint64_t last_callback_ms;
    int initialized;
} mixer;

static void *mix_callback(snd_stream_hnd_t handle, int requested,
                          int *received) {
    (void)handle;
    if(requested < 0 || requested > MIX_BUFFER_BYTES) {
        *received = 0;
        return mixer.output;
    }
    int count = requested / 2;
    mutex_lock(&mixer.lock);
    uint64_t callback_ms = timer_ms_gettime64();
    if(mixer.last_callback_ms) {
        uint64_t gap = callback_ms - mixer.last_callback_ms;
        if(gap > mixer.max_callback_gap_ms)
            mixer.max_callback_gap_ms = (uint32_t)gap;
        if(gap > OUTPUT_DRAIN_MS) ++mixer.callback_risks;
    }
    mixer.last_callback_ms = callback_ms;
    ++mixer.callbacks;
    for(int i = 0; i < count; ++i) {
        int32_t mixed = 0;
        for(int bus_id = 0; bus_id < AUDIO_BUS_COUNT; ++bus_id) {
            mix_bus_t *bus = &mixer.buses[bus_id];
            if(!bus->clip) continue;
            if(bus->position >= bus->clip->count ||
               (bus->stopping && bus->gain <= 0)) {
                bus->clip = NULL;
                bus->gain = 0;
                continue;
            }
            int gain = bus->gain;
            size_t remaining = bus->clip->count - bus->position;
            if(remaining < RAMP_SAMPLES && gain > (int)remaining)
                gain = (int)remaining;
            mixed += (int32_t)bus->clip->samples[bus->position++] * gain /
                     RAMP_SAMPLES;
            if(bus->position == bus->clip->count)
                bus->tail_deadline_ms = callback_ms + OUTPUT_DRAIN_MS;
            if(bus->stopping) {
                --bus->gain;
            } else if(bus->gain < RAMP_SAMPLES) {
                ++bus->gain;
            }
        }
        if(mixed > 32767) mixed = 32767;
        if(mixed < -32768) mixed = -32768;
        mixer.output[i] = (int16_t)mixed;
    }
    mutex_unlock(&mixer.lock);
    if(requested & 1) ((uint8_t *)mixer.output)[requested - 1] = 0;
    *received = requested;
    return mixer.output;
}

static void *mix_worker(void *unused) {
    (void)unused;
    while(mixer.running) {
        uint64_t now = timer_ms_gettime64();
        if(mixer.last_poll_ms) {
            uint64_t gap = now - mixer.last_poll_ms;
            if(gap > mixer.max_gap_ms) mixer.max_gap_ms = (uint32_t)gap;
            if(gap > REFILL_DEADLINE_MS) ++mixer.refill_risks;
        }
        mixer.last_poll_ms = now;
        ++mixer.polls;
        if(snd_stream_poll(mixer.handle) < 0) ++mixer.failures;
        thd_sleep(2);
    }
    return NULL;
}

int audio_mixer_init(void) {
    if(mixer.initialized) return 0;
    memset(&mixer, 0, sizeof(mixer));
    mixer.handle = SND_STREAM_INVALID;
    mixer.output = memalign(32, MIX_BUFFER_BYTES);
    if(!mixer.output) return -1;
    memset(mixer.output, 0, MIX_BUFFER_BYTES);
    mutex_init(&mixer.lock, MUTEX_TYPE_NORMAL);
    mixer.handle = snd_stream_alloc(mix_callback, MIX_BUFFER_BYTES);
    if(mixer.handle == SND_STREAM_INVALID) {
        mutex_destroy(&mixer.lock);
        free(mixer.output);
        mixer.output = NULL;
        return -1;
    }
    snd_stream_volume(mixer.handle, 255);
    snd_stream_queue_enable(mixer.handle);
    snd_stream_start(mixer.handle, MIX_RATE, 0);
    snd_stream_queue_go(mixer.handle);
    mixer.running = 1;
    mixer.worker = thd_create(0, mix_worker, NULL);
    if(!mixer.worker) {
        mixer.running = 0;
        snd_stream_stop(mixer.handle);
        snd_stream_queue_disable(mixer.handle);
        snd_stream_destroy(mixer.handle);
        mixer.handle = SND_STREAM_INVALID;
        mutex_destroy(&mixer.lock);
        free(mixer.output);
        mixer.output = NULL;
        return -1;
    }
    mixer.initialized = 1;
    return 0;
}

audio_clip_t *audio_mixer_load_clip(const char *path) {
    FILE *file = fopen(path, "rb");
    if(!file) return NULL;
    long bytes;
    if(fseek(file, 0, SEEK_END) != 0 || (bytes = ftell(file)) <= 0 ||
       (bytes & 1) || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }
    audio_clip_t *clip = malloc(sizeof(*clip));
    if(!clip) {
        fclose(file);
        return NULL;
    }
    clip->samples = malloc((size_t)bytes);
    clip->count = (size_t)bytes / 2;
    if(!clip->samples || fread(clip->samples, 1, (size_t)bytes, file) !=
                         (size_t)bytes) {
        fclose(file);
        free(clip->samples);
        free(clip);
        return NULL;
    }
    fclose(file);
    return clip;
}

void audio_mixer_free_clip(audio_clip_t *clip) {
    if(!clip) return;
    if(mixer.initialized) {
        mutex_lock(&mixer.lock);
        for(int i = 0; i < AUDIO_BUS_COUNT; ++i) {
            if(mixer.buses[i].clip == clip) {
                mixer.buses[i].clip = NULL;
                mixer.buses[i].gain = 0;
                mixer.buses[i].tail_deadline_ms = 0;
            }
        }
        mutex_unlock(&mixer.lock);
    }
    free(clip->samples);
    free(clip);
}

void audio_mixer_play(int bus, const audio_clip_t *clip) {
    if(!mixer.initialized || bus < 0 || bus >= AUDIO_BUS_COUNT || !clip) return;
    mutex_lock(&mixer.lock);
    mixer.buses[bus].clip = clip;
    mixer.buses[bus].position = 0;
    mixer.buses[bus].gain = 0;
    mixer.buses[bus].stopping = 0;
    mixer.buses[bus].tail_deadline_ms = 0;
    mutex_unlock(&mixer.lock);
}

void audio_mixer_stop(int bus) {
    if(!mixer.initialized || bus < 0 || bus >= AUDIO_BUS_COUNT) return;
    mutex_lock(&mixer.lock);
    mixer.buses[bus].stopping = 1;
    mutex_unlock(&mixer.lock);
}

int audio_mixer_bus_busy(int bus) {
    if(!mixer.initialized || bus < 0 || bus >= AUDIO_BUS_COUNT) return 0;
    mutex_lock(&mixer.lock);
    const mix_bus_t *source = &mixer.buses[bus];
    int busy = source->clip != NULL ||
               timer_ms_gettime64() < source->tail_deadline_ms;
    mutex_unlock(&mixer.lock);
    return busy;
}

void audio_mixer_report(void) {
    if(!mixer.initialized) return;
    printf("RE1DC audio: %lu polls, %lu failures, %lu callbacks, max poll gap %lu ms, %lu refill risks, max callback gap %lu ms, %lu callback risks\n",
           (unsigned long)mixer.polls, (unsigned long)mixer.failures,
           (unsigned long)mixer.callbacks, (unsigned long)mixer.max_gap_ms,
           (unsigned long)mixer.refill_risks,
           (unsigned long)mixer.max_callback_gap_ms,
           (unsigned long)mixer.callback_risks);
}

void audio_mixer_shutdown(void) {
    if(!mixer.initialized) return;
    mixer.running = 0;
    thd_join(mixer.worker, NULL);
    audio_mixer_report();
    snd_stream_stop(mixer.handle);
    snd_stream_queue_disable(mixer.handle);
    snd_stream_destroy(mixer.handle);
    mutex_destroy(&mixer.lock);
    free(mixer.output);
    memset(&mixer, 0, sizeof(mixer));
}
