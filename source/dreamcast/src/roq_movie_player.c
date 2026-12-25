#include "roq_movie_player.h"
#include "../third_party/libdreamroq/include/dreamroqlib.h"

#include <kos.h>
#include <dc/maple.h>
#include <dc/maple/controller.h>
#include <dc/pvr.h>
#include <dc/sound/stream.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VIDEO_WIDTH 320
#define VIDEO_HEIGHT 240
#define TEXTURE_WIDTH 512
#define TEXTURE_HEIGHT 256
#define FRAME_BYTES (TEXTURE_WIDTH * TEXTURE_HEIGHT * 2)
#define FRAME_QUEUE_CAPACITY 8
#define FRAME_PREFILL 5
#define AUDIO_RING_BYTES (128 * 1024)
#define AUDIO_STREAM_BYTES (16 * 1024)
#define AUDIO_PREFILL_BYTES (16 * 1024)

typedef struct {
    uint8_t *frames;
    unsigned int read_index, write_index, queued, decoded;
    uint8_t *audio_ring;
    unsigned int audio_read, audio_write, audio_queued;
    uint64_t audio_decoded_bytes;
    uint8_t *audio_output;
    unsigned int audio_underruns;
    mutex_t mutex;
    volatile int stop, finished;
    int decoder_result;
    kthread_t *thread;
    snd_stream_hnd_t sound;
    uint32_t sample_rate;
    pvr_ptr_t textures[2];
    pvr_poly_hdr_t headers[2];
    pvr_vertex_t vertices[4];
    int current_texture;
    const char *path;
} roq_player_t;

static roq_player_t *active_player;

static uint32_t buttons_now(void) {
    maple_device_t *device = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
    cont_state_t *state = device ? maple_dev_status(device) : NULL;
    return state ? state->buttons : 0;
}

static int on_video(unsigned short *frame, int width, int height,
                    int stride, int texture_height) {
    roq_player_t *p = active_player;
    if(width != VIDEO_WIDTH || height != VIDEO_HEIGHT ||
       stride != TEXTURE_WIDTH || texture_height != TEXTURE_HEIGHT)
        return ROQ_INVALID_DIMENSION;
    while(!p->stop) {
        mutex_lock(&p->mutex);
        if(p->queued < FRAME_QUEUE_CAPACITY) {
            memcpy(p->frames + p->write_index * FRAME_BYTES, frame, FRAME_BYTES);
            p->write_index = (p->write_index + 1) % FRAME_QUEUE_CAPACITY;
            ++p->queued;
            ++p->decoded;
            mutex_unlock(&p->mutex);
            return ROQ_SUCCESS;
        }
        mutex_unlock(&p->mutex);
        thd_pass();
    }
    return ROQ_CLIENT_PROBLEM;
}

static int on_audio(unsigned char *bytes, int byte_count, int channels) {
    roq_player_t *p = active_player;
    unsigned int copied = 0;
    if(channels != 1 || byte_count < 0)
        return ROQ_CLIENT_PROBLEM;
    while(copied < (unsigned int)byte_count && !p->stop) {
        unsigned int free_bytes, amount, contiguous;
        mutex_lock(&p->mutex);
        free_bytes = AUDIO_RING_BYTES - p->audio_queued;
        contiguous = AUDIO_RING_BYTES - p->audio_write;
        amount = (unsigned int)byte_count - copied;
        if(amount > free_bytes) amount = free_bytes;
        if(amount > contiguous) amount = contiguous;
        if(amount) {
            memcpy(p->audio_ring + p->audio_write, bytes + copied, amount);
            p->audio_write = (p->audio_write + amount) % AUDIO_RING_BYTES;
            p->audio_queued += amount;
            copied += amount;
        }
        mutex_unlock(&p->mutex);
        if(!amount) thd_pass();
    }
    if(!p->stop) p->audio_decoded_bytes += (unsigned int)byte_count;
    return p->stop ? ROQ_CLIENT_PROBLEM : ROQ_SUCCESS;
}

static int on_quit(void) {
    return active_player->stop;
}

static void *decoder_thread(void *argument) {
    roq_player_t *p = argument;
    p->decoder_result = roq_play((char *)p->path, 0, on_video, on_audio, on_quit);
    p->finished = 1;
    return NULL;
}

static void *sound_callback(snd_stream_hnd_t handle, int requested,
                            int *received) {
    roq_player_t *p = snd_stream_get_userdata(handle);
    unsigned int take, first;
    mutex_lock(&p->mutex);
    take = p->audio_queued < (unsigned int)requested ? p->audio_queued
                                                    : (unsigned int)requested;
    first = AUDIO_RING_BYTES - p->audio_read;
    if(first > take) first = take;
    memcpy(p->audio_output, p->audio_ring + p->audio_read, first);
    memcpy(p->audio_output + first, p->audio_ring, take - first);
    p->audio_read = (p->audio_read + take) % AUDIO_RING_BYTES;
    p->audio_queued -= take;
    mutex_unlock(&p->mutex);
    if(take < (unsigned int)requested) {
        memset(p->audio_output + take, 0, (unsigned int)requested - take);
        ++p->audio_underruns;
    }
    *received = requested;
    return p->audio_output;
}

static void vertex(pvr_vertex_t *v, float x, float y, float u, float uv,
                   uint32_t flags) {
    v->flags = flags;
    v->x = x; v->y = y; v->z = 1.0f;
    v->u = u; v->v = uv;
    v->argb = 0xffffffff;
    v->oargb = 0;
}

static int setup_video(roq_player_t *p) {
    pvr_poly_cxt_t context;
    for(int i = 0; i < 2; ++i) {
        p->textures[i] = pvr_mem_malloc(FRAME_BYTES);
        if(!p->textures[i]) return -1;
        sq_set(p->textures[i], 0, FRAME_BYTES);
        pvr_poly_cxt_txr(&context, PVR_LIST_OP_POLY,
                         PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED,
                         TEXTURE_WIDTH, TEXTURE_HEIGHT, p->textures[i],
                         PVR_FILTER_BILINEAR);
        pvr_poly_compile(&p->headers[i], &context);
    }
    float bottom = (VIDEO_HEIGHT - 0.5f) / TEXTURE_HEIGHT;
    vertex(&p->vertices[0], 0, 0, 0, 0, PVR_CMD_VERTEX);
    float right = (float)VIDEO_WIDTH / TEXTURE_WIDTH;
    vertex(&p->vertices[1], 640, 0, right, 0, PVR_CMD_VERTEX);
    vertex(&p->vertices[2], 0, 480, 0, bottom, PVR_CMD_VERTEX);
    vertex(&p->vertices[3], 640, 480, right, bottom, PVR_CMD_VERTEX_EOL);
    return 0;
}

static unsigned int queued_video(roq_player_t *p) {
    unsigned int count;
    mutex_lock(&p->mutex);
    count = p->queued;
    mutex_unlock(&p->mutex);
    return count;
}

static unsigned int queued_audio(roq_player_t *p) {
    unsigned int count;
    mutex_lock(&p->mutex);
    count = p->audio_queued;
    mutex_unlock(&p->mutex);
    return count;
}

static int present(roq_player_t *p) {
    mutex_lock(&p->mutex);
    if(!p->queued) {
        mutex_unlock(&p->mutex);
        return 0;
    }
    p->current_texture ^= 1;
    pvr_txr_load(p->frames + p->read_index * FRAME_BYTES,
                 p->textures[p->current_texture], FRAME_BYTES);
    p->read_index = (p->read_index + 1) % FRAME_QUEUE_CAPACITY;
    --p->queued;
    mutex_unlock(&p->mutex);
    return 1;
}

static void status_box(float x, float y, uint32_t color) {
    pvr_poly_cxt_t context;
    pvr_poly_hdr_t header;
    pvr_vertex_t v;
    pvr_poly_cxt_col(&context, PVR_LIST_TR_POLY);
    context.gen.alpha = PVR_ALPHA_ENABLE;
    context.blend.src = PVR_BLEND_SRCALPHA;
    context.blend.dst = PVR_BLEND_INVSRCALPHA;
    pvr_poly_compile(&header, &context);
    pvr_prim(&header, sizeof(header));
    vertex(&v, x, y, 0, 0, PVR_CMD_VERTEX);
    v.argb = color;
    pvr_prim(&v, sizeof(v));
    v.x = x + 9;
    pvr_prim(&v, sizeof(v));
    v.x = x; v.y = y + 9;
    pvr_prim(&v, sizeof(v));
    v.x = x + 9; v.flags = PVR_CMD_VERTEX_EOL;
    pvr_prim(&v, sizeof(v));
}

/* Hold X: red = worst picture delay; cyan = ready pictures; magenta = sound underrun. */
static void draw_status(roq_player_t *p, unsigned int max_late) {
    unsigned int ready = queued_video(p);
    for(unsigned int i = 0; i < FRAME_QUEUE_CAPACITY; ++i) {
        status_box(12 + 11 * i, 12,
                   i < max_late ? 0xffff3030 : 0x99000000);
        status_box(12 + 11 * i, 24,
                   i < ready ? 0xff30dfff : 0x99000000);
    }
    if(p->audio_underruns)
        status_box(12, 36, 0xffff00ff);
}

static void cleanup(roq_player_t *p) {
    p->stop = 1;
    if(p->thread) thd_join(p->thread, NULL);
    if(p->sound != SND_STREAM_INVALID) {
        snd_stream_stop(p->sound);
        snd_stream_queue_disable(p->sound);
        snd_stream_destroy(p->sound);
    }
    if(p->textures[0]) pvr_mem_free(p->textures[0]);
    if(p->textures[1]) pvr_mem_free(p->textures[1]);
    mutex_destroy(&p->mutex);
    free(p->frames);
    free(p->audio_ring);
    free(p->audio_output);
    active_player = NULL;
}

int roq_movie_play(const char *path, uint32_t sample_rate, double frame_rate,
                   double cancel_delay_seconds, uint32_t cancel_buttons) {
    roq_player_t p;
    unsigned int shown = 0, max_late = 0;
    uint32_t previous_buttons;
    uint64_t start_time;
    int result = -1;
    memset(&p, 0, sizeof(p));
    p.sound = SND_STREAM_INVALID;
    p.path = path;
    p.sample_rate = sample_rate;
    mutex_init(&p.mutex, MUTEX_TYPE_NORMAL);
    p.frames = memalign(32, FRAME_QUEUE_CAPACITY * FRAME_BYTES);
    p.audio_ring = memalign(32, AUDIO_RING_BYTES);
    p.audio_output = memalign(32, AUDIO_STREAM_BYTES);
    if(!p.frames || !p.audio_ring || !p.audio_output || setup_video(&p) != 0)
        goto done;
    p.sound = snd_stream_alloc(sound_callback, AUDIO_STREAM_BYTES);
    if(p.sound == SND_STREAM_INVALID) goto done;
    snd_stream_set_userdata(p.sound, &p);
    snd_stream_volume(p.sound, 255);
    active_player = &p;
    p.thread = thd_create(0, decoder_thread, &p);
    if(!p.thread) goto done;
    previous_buttons = buttons_now();
    while(!p.finished &&
          (queued_video(&p) < FRAME_PREFILL ||
           queued_audio(&p) < AUDIO_PREFILL_BYTES))
        thd_pass();
    if(!present(&p)) goto done;
    shown = 1;
    snd_stream_queue_enable(p.sound);
    snd_stream_start(p.sound, sample_rate, 0);
    snd_stream_queue_go(p.sound);
    start_time = timer_ns_gettime64();

    for(;;) {
        uint32_t buttons = buttons_now();
        uint64_t now;
        double elapsed;
        unsigned int wanted;
        pvr_wait_ready();
        now = timer_ns_gettime64();
        elapsed = (double)(now - start_time) / 1000000000.0;
        if(elapsed >= cancel_delay_seconds &&
           ((buttons & ~previous_buttons) & cancel_buttons)) {
            result = 1;
            break;
        }
        previous_buttons = buttons;
        wanted = (unsigned int)(elapsed * frame_rate) + 1;
        if(wanted > shown && present(&p)) ++shown;
        if(wanted > shown && wanted - shown > max_late)
            max_late = wanted - shown;
        snd_stream_poll(p.sound);
        pvr_scene_begin();
        pvr_list_begin(PVR_LIST_OP_POLY);
        pvr_prim(&p.headers[p.current_texture], sizeof(pvr_poly_hdr_t));
        for(int i = 0; i < 4; ++i)
            pvr_prim(&p.vertices[i], sizeof(pvr_vertex_t));
        pvr_list_finish();
        pvr_list_begin(PVR_LIST_TR_POLY);
        if(buttons & CONT_X) draw_status(&p, max_late);
        pvr_list_finish();
        pvr_scene_finish();
        /* The last picture is not the end of the soundtrack. The old exit
           stopped the AICA stream as soon as video drained, cutting off any
           audio still queued (and potentially leaving a sharp final sample).
           Wait for both the decoded PCM duration and the software audio ring. */
        if(p.finished) {
            double audio_duration = (double)p.audio_decoded_bytes /
                                    (2.0 * (double)sample_rate);
            if(queued_video(&p) == 0 && queued_audio(&p) == 0 &&
               elapsed >= (double)shown / frame_rate &&
               elapsed >= audio_duration + 0.05) {
                result = p.decoder_result == ROQ_SUCCESS ? 0 : -1;
                break;
            }
        }
    }
    printf("RE1DC RoQ: %u decoded, %u shown, max %u late, %u audio underruns, %lu PCM bytes, result %d\n",
           p.decoded, shown, max_late, p.audio_underruns,
           (unsigned long)p.audio_decoded_bytes, p.decoder_result);
done:
    cleanup(&p);
    return result;
}
