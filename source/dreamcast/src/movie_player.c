#include "movie_player.h"

#include <kos.h>
#include <dc/maple.h>
#include <dc/maple/controller.h>
#include <dc/pvr.h>
#include <dc/sound/stream.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEXTURE_WIDTH 256
#define TEXTURE_HEIGHT 256
#define FRAME_QUEUE_CAPACITY 16
#define FRAME_PREFILL_COUNT 12
#define AUDIO_BUFFER_BYTES (64 * 1024)

typedef struct {
    FILE *video_file;
    int width;
    int height;
    size_t frame_bytes;

    uint8_t *frames;
    uint8_t *read_buffer;
    uint8_t *present_buffer;
    unsigned int queue_read;
    unsigned int queue_write;
    unsigned int queue_count;
    unsigned int decoded_frames;
    volatile int decoder_finished;
    volatile int stop_decoder;
    mutex_t queue_mutex;
    kthread_t *decoder_thread;

    pvr_ptr_t textures[2];
    int current_texture;
    pvr_poly_hdr_t headers[2];
    pvr_vertex_t vertices[4];

    FILE *pcm_file;
    size_t pcm_size;
    size_t pcm_position;
    unsigned int audio_read_errors;
    uint8_t *audio_buffer;
    snd_stream_hnd_t audio_handle;
    uint32_t sample_rate;
} movie_player_t;

static uint32_t controller_buttons(void) {
    maple_device_t *controller = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
    cont_state_t *state = controller ? maple_dev_status(controller) : NULL;
    return state ? state->buttons : 0;
}

static int open_audio_file(movie_player_t *player, const char *path) {
    long length;

    player->pcm_file = fopen(path, "rb");
    if(!player->pcm_file)
        return -1;
    if(fseek(player->pcm_file, 0, SEEK_END) != 0 ||
       (length = ftell(player->pcm_file)) <= 0 ||
       fseek(player->pcm_file, 0, SEEK_SET) != 0) {
        return -1;
    }
    player->pcm_size = (size_t)length;
    return 0;
}

static void *audio_callback(snd_stream_hnd_t handle, int bytes_requested,
                            int *bytes_received) {
    movie_player_t *player = snd_stream_get_userdata(handle);
    size_t requested = (size_t)bytes_requested;
    size_t remaining = player->pcm_size - player->pcm_position;
    size_t to_read = remaining < requested ? remaining : requested;
    size_t copied = to_read ? fread(player->audio_buffer, 1, to_read,
                                   player->pcm_file) : 0;

    if(copied != to_read)
        ++player->audio_read_errors;
    if(copied < requested)
        memset(player->audio_buffer + copied, 0, requested - copied);
    player->pcm_position += copied;
    *bytes_received = bytes_requested;
    return player->audio_buffer;
}

static void *decode_thread(void *argument) {
    movie_player_t *player = argument;
    while(!player->stop_decoder) {
        size_t read_bytes = fread(player->read_buffer, 1, player->frame_bytes,
                                  player->video_file);
        if(read_bytes != player->frame_bytes) {
            if(read_bytes != 0)
                printf("RE1DC movie: short native video frame\n");
            player->decoder_finished = 1;
            return NULL;
        }
        while(!player->stop_decoder) {
            mutex_lock(&player->queue_mutex);
            if(player->queue_count < FRAME_QUEUE_CAPACITY) {
                uint8_t *destination =
                    player->frames + player->queue_write * player->frame_bytes;
                /* Frames are already laid out for the PVR YUV converter. */
                memcpy(destination, player->read_buffer, player->frame_bytes);
                player->queue_write =
                    (player->queue_write + 1) % FRAME_QUEUE_CAPACITY;
                ++player->queue_count;
                ++player->decoded_frames;
                mutex_unlock(&player->queue_mutex);
                break;
            }
            mutex_unlock(&player->queue_mutex);
            thd_pass();
        }
    }
    player->decoder_finished = 1;
    return NULL;
}

static void setup_vertex(pvr_vertex_t *vertex, float x, float y, float u,
                         float v, uint32_t flags) {
    vertex->flags = flags;
    vertex->x = x;
    vertex->y = y;
    vertex->z = 1.0f;
    vertex->u = u;
    vertex->v = v;
    vertex->argb = 0xffffffff;
    vertex->oargb = 0;
}

static int setup_video(movie_player_t *player) {
    pvr_poly_cxt_t context;
    float u;
    float v;

    if(player->width <= 0 || player->height <= 0 ||
       player->width > TEXTURE_WIDTH || player->height > TEXTURE_HEIGHT ||
       (player->width & 15) != 0 || (player->height & 15) != 0) {
        printf("RE1DC movie: unsupported dimensions %dx%d\n", player->width,
               player->height);
        return -1;
    }

    for(int i = 0; i < 2; ++i) {
        player->textures[i] =
            pvr_mem_malloc(TEXTURE_WIDTH * TEXTURE_HEIGHT * 2);
        if(!player->textures[i])
            return -1;
        sq_set(player->textures[i], 0, TEXTURE_WIDTH * TEXTURE_HEIGHT * 2);
        pvr_poly_cxt_txr(&context, PVR_LIST_OP_POLY,
                         PVR_TXRFMT_YUV422 | PVR_TXRFMT_NONTWIDDLED,
                         TEXTURE_WIDTH, TEXTURE_HEIGHT, player->textures[i],
                         PVR_FILTER_BILINEAR);
        pvr_poly_compile(&player->headers[i], &context);
    }

    u = (float)player->width / (float)TEXTURE_WIDTH;
    /* Bilinear sampling at exactly row 240 pulls colour from the unused YUV
       padding, which shows as a green line at the bottom on VGA hardware. */
    v = ((float)player->height - 0.5f) / (float)TEXTURE_HEIGHT;
    setup_vertex(&player->vertices[0], 0.0f, 0.0f, 0.0f, 0.0f,
                 PVR_CMD_VERTEX);
    setup_vertex(&player->vertices[1], 640.0f, 0.0f, u, 0.0f,
                 PVR_CMD_VERTEX);
    setup_vertex(&player->vertices[2], 0.0f, 480.0f, 0.0f, v,
                 PVR_CMD_VERTEX);
    setup_vertex(&player->vertices[3], 640.0f, 480.0f, u, v,
                 PVR_CMD_VERTEX_EOL);
    return 0;
}

static void upload_frame(movie_player_t *player, const uint8_t *frame) {
    const uint32_t *source = (const uint32_t *)frame;
    const int macroblock_width = player->width / 16;
    const int macroblock_height = player->height / 16;

    player->current_texture ^= 1;
    PVR_SET(PVR_YUV_ADDR,
            ((uint32_t)player->textures[player->current_texture]) & 0xffffff);
    PVR_SET(PVR_YUV_CFG, (((TEXTURE_HEIGHT / 16) - 1) << 8) |
                         ((TEXTURE_WIDTH / 16) - 1));
    PVR_GET(PVR_YUV_CFG);

    for(int y = 0; y < macroblock_height; ++y) {
        for(int x = 0; x < macroblock_width; ++x, source += 96)
            sq_cpy((void *)PVR_TA_YUV_CONV, (const void *)source, 384);
        for(int x = macroblock_width; x < TEXTURE_WIDTH / 16; ++x)
            sq_set((void *)PVR_TA_YUV_CONV, 0, 384);
    }
    for(int y = macroblock_height; y < TEXTURE_HEIGHT / 16; ++y)
        sq_set((void *)PVR_TA_YUV_CONV, 0, 384 * (TEXTURE_WIDTH / 16));
}

static void draw_frame(const movie_player_t *player) {
    pvr_prim(&player->headers[player->current_texture], sizeof(pvr_poly_hdr_t));
    for(int i = 0; i < 4; ++i)
        pvr_prim(&player->vertices[i], sizeof(pvr_vertex_t));
}

static unsigned int queued_frames(movie_player_t *player);

static void draw_status_box(float left, float top, uint32_t color) {
    pvr_poly_cxt_t context;
    pvr_poly_hdr_t header;
    pvr_vertex_t vertex;
    pvr_poly_cxt_col(&context, PVR_LIST_TR_POLY);
    context.gen.alpha = PVR_ALPHA_ENABLE;
    context.blend.src = PVR_BLEND_SRCALPHA;
    context.blend.dst = PVR_BLEND_INVSRCALPHA;
    pvr_poly_compile(&header, &context);
    pvr_prim(&header, sizeof(header));
    setup_vertex(&vertex, left, top, 0.0f, 0.0f, PVR_CMD_VERTEX);
    vertex.argb = color;
    pvr_prim(&vertex, sizeof(vertex));
    vertex.x = left + 9.0f;
    pvr_prim(&vertex, sizeof(vertex));
    vertex.x = left;
    vertex.y = top + 9.0f;
    pvr_prim(&vertex, sizeof(vertex));
    vertex.x = left + 9.0f;
    vertex.flags = PVR_CMD_VERTEX_EOL;
    pvr_prim(&vertex, sizeof(vertex));
}

/* Hold X to view the real-hardware diagnostic: red boxes are the largest
   picture delay in frames, cyan boxes are pictures waiting in the queue. */
static void draw_status(movie_player_t *player, unsigned int max_late) {
    unsigned int queued = queued_frames(player);
    for(unsigned int i = 0; i < FRAME_QUEUE_CAPACITY; ++i) {
        draw_status_box(12.0f + i * 11.0f, 12.0f,
                        i < max_late ? 0xffff3030 : 0x99000000);
        draw_status_box(12.0f + i * 11.0f, 24.0f,
                        i < queued ? 0xff30dfff : 0x99000000);
    }
    if(player->audio_read_errors)
        draw_status_box(12.0f, 36.0f, 0xffff00ff);
}

/* Present the next original picture once its 10 Hz slot is due. Even when a
   disc read is late, never jump over pictures: lateness is measured below so the
   underlying throughput problem can be corrected on real hardware. */
static unsigned int present_due_frames(movie_player_t *player,
                                       unsigned int wanted_total,
                                       unsigned int presented_total) {
    if(wanted_total <= presented_total)
        return 0;

    mutex_lock(&player->queue_mutex);
    if(player->queue_count) {
        memcpy(player->present_buffer,
               player->frames + player->queue_read * player->frame_bytes,
               player->frame_bytes);
        player->queue_read = (player->queue_read + 1) % FRAME_QUEUE_CAPACITY;
        --player->queue_count;
        mutex_unlock(&player->queue_mutex);
        upload_frame(player, player->present_buffer);
        return 1;
    }
    mutex_unlock(&player->queue_mutex);
    return 0;
}

static unsigned int queued_frames(movie_player_t *player) {
    unsigned int count;
    mutex_lock(&player->queue_mutex);
    count = player->queue_count;
    mutex_unlock(&player->queue_mutex);
    return count;
}

static void destroy_player(movie_player_t *player) {
    player->stop_decoder = 1;
    if(player->decoder_thread)
        thd_join(player->decoder_thread, NULL);
    if(player->audio_handle != SND_STREAM_INVALID) {
        snd_stream_stop(player->audio_handle);
        snd_stream_queue_disable(player->audio_handle);
        snd_stream_destroy(player->audio_handle);
    }
    if(player->textures[0])
        pvr_mem_free(player->textures[0]);
    if(player->textures[1])
        pvr_mem_free(player->textures[1]);
    if(player->video_file)
        fclose(player->video_file);
    mutex_destroy(&player->queue_mutex);
    free(player->audio_buffer);
    if(player->pcm_file)
        fclose(player->pcm_file);
    free(player->frames);
    free(player->read_buffer);
    free(player->present_buffer);
}

int movie_player_play(const char *video_path, const char *pcm_path,
                      uint32_t sample_rate, double frame_rate,
                      double cancel_delay_seconds,
                      uint32_t cancel_buttons) {
    movie_player_t player;
    uint32_t previous_buttons;
    unsigned int presented = 0;
    unsigned int underruns = 0;
    unsigned int max_late_frames = 0;
    uint64_t start_time;
    int skipped = 0;
    int result = -1;

    memset(&player, 0, sizeof(player));
    player.audio_handle = SND_STREAM_INVALID;
    player.sample_rate = sample_rate;
    mutex_init(&player.queue_mutex, MUTEX_TYPE_NORMAL);

    player.video_file = fopen(video_path, "rb");
    if(!player.video_file || open_audio_file(&player, pcm_path) != 0)
        goto cleanup;
    player.width = 256;
    player.height = 240;
    player.frame_bytes = (size_t)(player.width / 16) *
                         (size_t)(player.height / 16) * 384;
    player.frames = memalign(32, player.frame_bytes * FRAME_QUEUE_CAPACITY);
    player.read_buffer = memalign(32, player.frame_bytes);
    player.present_buffer = memalign(32, player.frame_bytes);
    player.audio_buffer = memalign(32, AUDIO_BUFFER_BYTES);
    if(!player.frames || !player.read_buffer || !player.present_buffer ||
       !player.audio_buffer ||
       setup_video(&player) != 0)
        goto cleanup;

    player.audio_handle = snd_stream_alloc(audio_callback, AUDIO_BUFFER_BYTES);
    if(player.audio_handle == SND_STREAM_INVALID)
        goto cleanup;
    snd_stream_set_userdata(player.audio_handle, &player);
    snd_stream_volume(player.audio_handle, 255);

    player.decoder_thread = thd_create(0, decode_thread, &player);
    if(!player.decoder_thread)
        goto cleanup;

    previous_buttons = controller_buttons();
    while(queued_frames(&player) < FRAME_PREFILL_COUNT &&
          !player.decoder_finished) {
        thd_pass();
    }

    if(present_due_frames(&player, 1, 0) != 1)
        goto cleanup;
    presented = 1;

    snd_stream_queue_enable(player.audio_handle);
    snd_stream_start(player.audio_handle, player.sample_rate, 0);
    snd_stream_queue_go(player.audio_handle);
    start_time = timer_ns_gettime64();

    while(1) {
        uint32_t buttons = controller_buttons();
        uint64_t now;
        double elapsed;
        unsigned int wanted;
        unsigned int taken;

        pvr_wait_ready();
        now = timer_ns_gettime64();
        elapsed = (double)(now - start_time) / 1000000000.0;
        if(elapsed >= cancel_delay_seconds &&
           ((buttons & ~previous_buttons) & cancel_buttons)) {
            skipped = 1;
            break;
        }
        previous_buttons = buttons;

        wanted = (unsigned int)(elapsed * frame_rate) + 1;
        taken = present_due_frames(&player, wanted, presented);
        if(wanted > presented + taken &&
           wanted - (presented + taken) > max_late_frames)
            max_late_frames = wanted - (presented + taken);
        if(taken == 0 && wanted > presented && !player.decoder_finished)
            ++underruns;
        presented += taken;

        snd_stream_poll(player.audio_handle);
        pvr_scene_begin();
        pvr_list_begin(PVR_LIST_OP_POLY);
        draw_frame(&player);
        pvr_list_finish();
        pvr_list_begin(PVR_LIST_TR_POLY);
        if(buttons & CONT_X)
            draw_status(&player, max_late_frames);
        pvr_list_finish();
        pvr_scene_finish();

        if(player.decoder_finished && queued_frames(&player) == 0 &&
           elapsed >= (double)presented / frame_rate)
            break;
    }

    result = skipped ? 1 : 0;
    printf("RE1DC movie: %u decoded, %u presented, max %u late, %u waits, %u audio read errors%s\n",
           player.decoded_frames, presented, max_late_frames, underruns,
           player.audio_read_errors,
           skipped ? ", skipped" : "");

cleanup:
    destroy_player(&player);
    return result;
}
