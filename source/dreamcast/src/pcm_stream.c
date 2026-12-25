#include "pcm_stream.h"

#include <kos.h>
#include <dc/sound/stream.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PCM_STREAM_BUFFER_BYTES (32 * 1024)

struct pcm_stream {
    uint8_t *data;
    size_t size;
    size_t position;
    uint8_t *buffer;
    snd_stream_hnd_t handle;
    uint32_t sample_rate;
    int started;
    volatile int worker_running;
    kthread_t *worker;
    uint32_t longest_poll_gap_ms;
    uint32_t poll_calls;
    uint32_t poll_failures;
    uint64_t last_poll_ms;
};

/* AICA consumes sound while the SH4 renders and waits for the PVR. Servicing
   the stream from the video loop alone can leave its DMA buffer empty. The
   callback reads only preloaded RAM, so this thread never blocks on the disc. */
static void *stream_worker(void *argument) {
    pcm_stream_t *stream = argument;
    while(stream->worker_running) {
        uint64_t now = timer_ms_gettime64();
        if(stream->last_poll_ms) {
            uint64_t gap = now - stream->last_poll_ms;
            if(gap > stream->longest_poll_gap_ms)
                stream->longest_poll_gap_ms = (uint32_t)gap;
        }
        stream->last_poll_ms = now;
        ++stream->poll_calls;
        if(snd_stream_poll(stream->handle) < 0)
            ++stream->poll_failures;
        thd_sleep(5);
    }
    return NULL;
}

static void *stream_callback(snd_stream_hnd_t handle, int bytes_requested,
                             int *bytes_received) {
    pcm_stream_t *stream = snd_stream_get_userdata(handle);
    size_t requested = (size_t)bytes_requested;
    size_t remaining = stream->size - stream->position;
    size_t copied = remaining < requested ? remaining : requested;

    if(copied)
        memcpy(stream->buffer, stream->data + stream->position, copied);
    if(copied < requested)
        memset(stream->buffer + copied, 0, requested - copied);
    stream->position += copied;
    *bytes_received = bytes_requested;
    return stream->buffer;
}

static int read_file(const char *path, uint8_t **data_out, size_t *size_out) {
    FILE *file = fopen(path, "rb");
    long size;
    uint8_t *data;

    if(!file)
        return -1;
    if(fseek(file, 0, SEEK_END) != 0 || (size = ftell(file)) <= 0 ||
       fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return -1;
    }
    data = malloc((size_t)size);
    if(!data || fread(data, 1, (size_t)size, file) != (size_t)size) {
        free(data);
        fclose(file);
        return -1;
    }
    fclose(file);
    *data_out = data;
    *size_out = (size_t)size;
    return 0;
}

pcm_stream_t *pcm_stream_create(const char *path, uint32_t sample_rate) {
    pcm_stream_t *stream = calloc(1, sizeof(*stream));
    if(!stream)
        return NULL;
    stream->handle = SND_STREAM_INVALID;
    stream->sample_rate = sample_rate;
    if(read_file(path, &stream->data, &stream->size) != 0) {
        pcm_stream_destroy(stream);
        return NULL;
    }
    stream->buffer = memalign(32, PCM_STREAM_BUFFER_BYTES);
    if(!stream->buffer) {
        pcm_stream_destroy(stream);
        return NULL;
    }
    stream->handle = snd_stream_alloc(stream_callback, PCM_STREAM_BUFFER_BYTES);
    if(stream->handle == SND_STREAM_INVALID) {
        pcm_stream_destroy(stream);
        return NULL;
    }
    snd_stream_set_userdata(stream->handle, stream);
    snd_stream_volume(stream->handle, 255);
    return stream;
}

int pcm_stream_start(pcm_stream_t *stream) {
    if(!stream || stream->handle == SND_STREAM_INVALID || stream->started)
        return -1;
    stream->position = 0;
    snd_stream_queue_enable(stream->handle);
    snd_stream_start(stream->handle, stream->sample_rate, 0);
    snd_stream_queue_go(stream->handle);
    stream->worker_running = 1;
    stream->worker = thd_create(0, stream_worker, stream);
    if(!stream->worker) {
        stream->worker_running = 0;
        snd_stream_stop(stream->handle);
        snd_stream_queue_disable(stream->handle);
        return -1;
    }
    stream->started = 1;
    return 0;
}

void pcm_stream_poll(pcm_stream_t *stream) {
    /* Kept for callers; the dedicated worker owns all stream polling. */
    (void)stream;
}

void pcm_stream_destroy(pcm_stream_t *stream) {
    if(!stream)
        return;
    if(stream->worker) {
        stream->worker_running = 0;
        thd_join(stream->worker, NULL);
        stream->worker = NULL;
    }
    if(stream->handle != SND_STREAM_INVALID) {
        snd_stream_stop(stream->handle);
        snd_stream_queue_disable(stream->handle);
        snd_stream_destroy(stream->handle);
    }
    if(stream->started)
        printf("RE1DC PCM: %lu polls, %lu errors, longest gap %lu ms, %lu/%lu source bytes\n",
               (unsigned long)stream->poll_calls,
               (unsigned long)stream->poll_failures,
               (unsigned long)stream->longest_poll_gap_ms,
               (unsigned long)stream->position,
               (unsigned long)stream->size);
    free(stream->buffer);
    free(stream->data);
    free(stream);
}
