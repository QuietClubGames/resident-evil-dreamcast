/* Dreamcast bring-up target for the Resident Evil PC decompilation.
 *
 * This follows the original PC startup data and ordering: Capcom movie,
 * OU opening/title movie, TITLE.PIX, the t_start.tim prompt/menu atlas, and
 * Evil01.wav when a title-menu choice is confirmed.
 */

#include <kos.h>
#include <dc/maple.h>
#include <dc/maple/controller.h>
#include <dc/pvr.h>
#include <dc/sound/stream.h>
#include "roq_movie_player.h"
#include "audio_mixer.h"
#include "scene_preview.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

KOS_INIT_FLAGS(INIT_DEFAULT);

#define TITLE_SOURCE_WIDTH  320
#define TITLE_SOURCE_HEIGHT 240
#define TITLE_TEXTURE_WIDTH 512
#define TITLE_TEXTURE_HEIGHT 256
#define PROMPT_TEXTURE_SIZE  256
#define SELECT_TEXTURE_SIZE  256
#define SELECT_FADE_IN_FRAMES  16
#define SELECT_CONFIRM_FRAMES 496

static pvr_ptr_t title_texture;
static pvr_ptr_t prompt_texture;
static pvr_ptr_t select_background_texture;
static pvr_ptr_t select_cards_texture;
static pvr_ptr_t first_room_textures[8];
static int first_room_point_sampling = 1;
static audio_clip_t *evil_voice;
static audio_clip_t *select_move_sound;
static audio_clip_t *select_confirm_sound;
static audio_clip_t *room_voice[256];
static audio_clip_t *room_sfx[48];
static unsigned room_sfx_channel;

typedef enum {
    SCREEN_TITLE,
    SCREEN_CHARACTER_SELECT,
    SCREEN_GAME_START_HANDOFF,
} screen_id_t;

typedef struct {
    int active;
    int phase;
    int render_frame;
    int16_t value;
    int16_t step;
    uint8_t alpha;
    int white;
} title_transition_t;

typedef struct {
    int selected;
    int animation_state;
    int animation_substate;
    int animation_timer;
    int swap_direction;
    int char0_x;
    int char0_y;
    int char0_scale;
    int char0_vel_x;
    int char0_vel_y;
    int char0_acc_x;
    int char0_acc_y;
    int char0_depth;
    int char1_x;
    int char1_y;
    int char1_scale;
    int char1_vel_x;
    int char1_vel_y;
    int char1_acc_x;
    int char1_acc_y;
    int char1_depth;
    int fade_in_frame;
    int confirm_frame;
} character_select_t;

static uint16_t psx_bgr555_to_pvr_rgb565(uint16_t pixel) {
    uint16_t red = pixel & 0x1f;
    uint16_t green = (pixel >> 5) & 0x1f;
    uint16_t blue = (pixel >> 10) & 0x1f;
    uint16_t green6 = (green << 1) | (green >> 4);
    return (uint16_t)((red << 11) | (green6 << 5) | blue);
}

static int read_exact_file(const char *path, void *buffer, size_t size) {
    FILE *stream = fopen(path, "rb");
    if(!stream) {
        printf("RE1DC: could not open %s\n", path);
        return -1;
    }
    size_t read_bytes = fread(buffer, 1, size, stream);
    fclose(stream);
    if(read_bytes != size) {
        printf("RE1DC: %s read was %lu bytes, expected %lu\n", path,
               (unsigned long)read_bytes, (unsigned long)size);
        return -1;
    }
    return 0;
}

static int load_rgb555_background(const char *path, pvr_ptr_t *texture) {
    const size_t source_bytes =
        TITLE_SOURCE_WIDTH * TITLE_SOURCE_HEIGHT * sizeof(uint16_t);
    const size_t padded_bytes =
        TITLE_TEXTURE_WIDTH * TITLE_TEXTURE_HEIGHT * sizeof(uint16_t);
    uint16_t *source = malloc(source_bytes);
    uint16_t *padded = memalign(32, padded_bytes);
    if(!source || !padded) {
        free(source);
        free(padded);
        return -1;
    }
    if(read_exact_file(path, source, source_bytes) != 0) {
        free(source);
        free(padded);
        return -1;
    }

    memset(padded, 0, padded_bytes);
    for(int y = 0; y < TITLE_SOURCE_HEIGHT; ++y) {
        for(int x = 0; x < TITLE_SOURCE_WIDTH; ++x) {
            padded[y * TITLE_TEXTURE_WIDTH + x] =
                psx_bgr555_to_pvr_rgb565(source[y * TITLE_SOURCE_WIDTH + x]);
        }
    }
    free(source);

    *texture = pvr_mem_malloc(padded_bytes);
    if(!*texture) {
        free(padded);
        return -1;
    }
    pvr_txr_load_ex(padded, *texture, TITLE_TEXTURE_WIDTH,
                    TITLE_TEXTURE_HEIGHT, PVR_TXRLOAD_16BPP);
    free(padded);
    return 0;
}

static int load_title_texture(void) {
    return load_rgb555_background("/cd/title.pix", &title_texture);
}

static uint32_t read_u32le(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

static int inspect_character_model(const char *path) {
    uint8_t directory[16];
    long size;
    FILE *file = fopen(path, "rb");
    if(!file || fseek(file, 0, SEEK_END) != 0) {
        if(file) fclose(file);
        return -1;
    }
    size = ftell(file);
    if(size < (long)sizeof(directory) ||
       fseek(file, size - (long)sizeof(directory), SEEK_SET) != 0 ||
       fread(directory, 1, sizeof(directory), file) != sizeof(directory)) {
        fclose(file);
        return -1;
    }
    fclose(file);
    uint32_t section0 = read_u32le(directory);
    uint32_t section1 = read_u32le(directory + 4);
    uint32_t section2 = read_u32le(directory + 8);
    uint32_t section3 = read_u32le(directory + 12);
    if(!(section0 < section1 && section1 < section2 &&
         section2 < section3 && section3 < (uint32_t)size - 16))
        return -1;
    printf("RE1DC: %s EMD sections %lu/%lu/%lu/%lu validated\n",
           path, (unsigned long)section0, (unsigned long)section1,
           (unsigned long)section2, (unsigned long)section3);
    return 0;
}

static int load_prompt_texture(void) {
    const size_t bytes =
        PROMPT_TEXTURE_SIZE * PROMPT_TEXTURE_SIZE * sizeof(uint16_t);
    uint16_t *pixels = memalign(32, bytes);
    if(!pixels)
        return -1;
    if(read_exact_file("/cd/t_start.argb4444", pixels, bytes) != 0) {
        free(pixels);
        return -1;
    }

    prompt_texture = pvr_mem_malloc(bytes);
    if(!prompt_texture) {
        free(pixels);
        return -1;
    }
    pvr_txr_load_ex(pixels, prompt_texture, PROMPT_TEXTURE_SIZE,
                    PROMPT_TEXTURE_SIZE, PVR_TXRLOAD_16BPP);
    free(pixels);
    return 0;
}

static int load_selection_textures(void) {
    const size_t background_source_bytes =
        TITLE_SOURCE_WIDTH * TITLE_SOURCE_HEIGHT * sizeof(uint16_t);
    const size_t background_texture_bytes =
        TITLE_TEXTURE_WIDTH * TITLE_TEXTURE_HEIGHT * sizeof(uint16_t);
    const size_t cards_bytes =
        SELECT_TEXTURE_SIZE * SELECT_TEXTURE_SIZE * sizeof(uint16_t);
    uint16_t *source = malloc(background_source_bytes);
    uint16_t *background = memalign(32, background_texture_bytes);
    uint16_t *cards = memalign(32, cards_bytes);

    if(!source || !background || !cards) {
        free(source);
        free(background);
        free(cards);
        return -1;
    }
    if(read_exact_file("/cd/sel_back.pix", source,
                       background_source_bytes) != 0 ||
       read_exact_file("/cd/select_b.argb1555", cards, cards_bytes) != 0) {
        free(source);
        free(background);
        free(cards);
        return -1;
    }

    memset(background, 0, background_texture_bytes);
    for(int y = 0; y < TITLE_SOURCE_HEIGHT; ++y) {
        for(int x = 0; x < TITLE_SOURCE_WIDTH; ++x) {
            background[y * TITLE_TEXTURE_WIDTH + x] =
                psx_bgr555_to_pvr_rgb565(
                    source[y * TITLE_SOURCE_WIDTH + x]);
        }
    }
    free(source);

    select_background_texture = pvr_mem_malloc(background_texture_bytes);
    select_cards_texture = pvr_mem_malloc(cards_bytes);
    if(!select_background_texture || !select_cards_texture) {
        free(background);
        free(cards);
        return -1;
    }
    pvr_txr_load_ex(background, select_background_texture,
                    TITLE_TEXTURE_WIDTH, TITLE_TEXTURE_HEIGHT,
                    PVR_TXRLOAD_16BPP);
    pvr_txr_load_ex(cards, select_cards_texture, SELECT_TEXTURE_SIZE,
                    SELECT_TEXTURE_SIZE, PVR_TXRLOAD_16BPP);
    free(background);
    free(cards);
    return 0;
}

static void submit_vertex(float x, float y, float u, float v, uint32_t color,
                          uint32_t flags) {
    pvr_vertex_t vertex;
    vertex.flags = flags;
    vertex.x = x;
    vertex.y = y;
    vertex.z = 1.0f;
    vertex.u = u;
    vertex.v = v;
    vertex.argb = color;
    vertex.oargb = 0;
    pvr_prim(&vertex, sizeof(vertex));
}

static void draw_quad_filtered(int list, uint32_t format, int texture_width,
                               int texture_height, pvr_ptr_t texture,
                               float left, float top, float right,
                               float bottom, float u0, float v0,
                               float u1, float v1, int filter) {
    pvr_poly_cxt_t context;
    pvr_poly_hdr_t header;
    pvr_poly_cxt_txr(&context, list, format, texture_width, texture_height,
                     texture, filter);
    if(list == PVR_LIST_TR_POLY) {
        context.gen.alpha = PVR_ALPHA_ENABLE;
        context.blend.src = PVR_BLEND_SRCALPHA;
        context.blend.dst = PVR_BLEND_INVSRCALPHA;
    }
    pvr_poly_compile(&header, &context);
    pvr_prim(&header, sizeof(header));
    submit_vertex(left, top, u0, v0, 0xffffffff, PVR_CMD_VERTEX);
    submit_vertex(right, top, u1, v0, 0xffffffff, PVR_CMD_VERTEX);
    submit_vertex(left, bottom, u0, v1, 0xffffffff, PVR_CMD_VERTEX);
    submit_vertex(right, bottom, u1, v1, 0xffffffff, PVR_CMD_VERTEX_EOL);
}

static void draw_quad(int list, uint32_t format, int texture_width,
                      int texture_height, pvr_ptr_t texture, float left,
                      float top, float right, float bottom, float u0, float v0,
                      float u1, float v1) {
    draw_quad_filtered(list, format, texture_width, texture_height,
                       texture, left, top, right, bottom, u0, v0, u1, v1,
                       PVR_FILTER_BILINEAR);
}

static void draw_tinted_quad(int list, uint32_t format, int texture_width,
                             int texture_height, pvr_ptr_t texture, float left,
                             float top, float right, float bottom, float u0,
                             float v0, float u1, float v1, uint32_t color) {
    pvr_poly_cxt_t context;
    pvr_poly_hdr_t header;
    pvr_poly_cxt_txr(&context, list, format, texture_width, texture_height,
                     texture, PVR_FILTER_BILINEAR);
    if(list == PVR_LIST_TR_POLY) {
        context.gen.alpha = PVR_ALPHA_ENABLE;
        context.blend.src = PVR_BLEND_SRCALPHA;
        context.blend.dst = PVR_BLEND_INVSRCALPHA;
    }
    pvr_poly_compile(&header, &context);
    pvr_prim(&header, sizeof(header));
    submit_vertex(left, top, u0, v0, color, PVR_CMD_VERTEX);
    submit_vertex(right, top, u1, v0, color, PVR_CMD_VERTEX);
    submit_vertex(left, bottom, u0, v1, color, PVR_CMD_VERTEX);
    submit_vertex(right, bottom, u1, v1, color, PVR_CMD_VERTEX_EOL);
}

static void draw_solid_quad(int list, float left, float top, float right,
                            float bottom, uint32_t color) {
    pvr_poly_cxt_t context;
    pvr_poly_hdr_t header;
    pvr_poly_cxt_col(&context, list);
    if(list == PVR_LIST_TR_POLY) {
        context.gen.alpha = PVR_ALPHA_ENABLE;
        context.blend.src = PVR_BLEND_SRCALPHA;
        context.blend.dst = PVR_BLEND_INVSRCALPHA;
    }
    pvr_poly_compile(&header, &context);
    pvr_prim(&header, sizeof(header));
    submit_vertex(left, top, 0.0f, 0.0f, color, PVR_CMD_VERTEX);
    submit_vertex(right, top, 0.0f, 0.0f, color, PVR_CMD_VERTEX);
    submit_vertex(left, bottom, 0.0f, 0.0f, color, PVR_CMD_VERTEX);
    submit_vertex(right, bottom, 0.0f, 0.0f, color, PVR_CMD_VERTEX_EOL);
}

static void draw_title(void) {
    draw_quad(PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565, TITLE_TEXTURE_WIDTH,
              TITLE_TEXTURE_HEIGHT, title_texture, 0.0f, 0.0f, 640.0f, 480.0f,
              0.0f, 0.0f,
              (float)TITLE_SOURCE_WIDTH / (float)TITLE_TEXTURE_WIDTH,
              (float)TITLE_SOURCE_HEIGHT / (float)TITLE_TEXTURE_HEIGHT);
}

static void draw_title_text(int selection) {
    static const int source_y[3] = {0, 83, 175};
    static const int source_height[3] = {54, 70, 70};
    static const int screen_y[3] = {24, 8, 8};
    const float left = 60.0f;
    const float top = (float)(2 * (120 + screen_y[selection] + 38));
    const float right = left + 512.0f;
    const float bottom = top + (float)(source_height[selection] * 2);
    const float v0 = (float)source_y[selection] / PROMPT_TEXTURE_SIZE;
    const float v1 =
        (float)(source_y[selection] + source_height[selection]) /
        PROMPT_TEXTURE_SIZE;
    draw_quad(PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444, PROMPT_TEXTURE_SIZE,
              PROMPT_TEXTURE_SIZE, prompt_texture, left, top, right, bottom,
              0.0f, v0, 1.0f, v1);
}

static float selection_scale(int original_scale) {
    return (float)(original_scale * -24 + 0x2680) / 4096.0f;
}

static void draw_character_card(int character, int x, int y,
                                int original_scale) {
    const float scale = selection_scale(original_scale);
    /* The original passes (position - 256,-152) to the sprite builder, which
       then adds CenterScreenOrigin's (160,120). */
    const float left = (float)((x - 96) * 2);
    const float top = (float)((y - 32) * 2);
    const float middle = left + 160.0f * scale;
    const float right = left + 384.0f * scale;
    const float bottom = top + 256.0f * scale;
    const float right_u0 = character == 0 ? 80.0f / 256.0f : 0.0f;
    const float right_u1 = character == 0 ? 192.0f / 256.0f
                                           : 112.0f / 256.0f;
    const float right_v0 = character == 0 ? 0.0f : 0.5f;
    const float right_v1 = character == 0 ? 0.5f : 1.0f;

    draw_tinted_quad(PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB1555,
                     SELECT_TEXTURE_SIZE, SELECT_TEXTURE_SIZE,
                     select_cards_texture, left, top, middle, bottom, 0.0f,
                     0.0f, 80.0f / 256.0f, 0.5f, 0xffffffff);
    draw_tinted_quad(PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB1555,
                     SELECT_TEXTURE_SIZE, SELECT_TEXTURE_SIZE,
                     select_cards_texture, middle, top, right, bottom,
                     right_u0, right_v0, right_u1, right_v1, 0xffffffff);
}

static void draw_character_shadow(int x, int y, int original_scale) {
    const float scale = selection_scale(original_scale);
    const float left = (float)((x - 96) * 2);
    const float top = (float)((y - 32) * 2);
    draw_solid_quad(PVR_LIST_TR_POLY, left, top,
                    left + 384.0f * scale, top + 256.0f * scale,
                    0x64000000);
}

static void draw_selection_cursor(int frame) {
    const float v0 = (frame & 0x30) == 0 ? 80.0f / 256.0f
                                         : 48.0f / 256.0f;
    draw_tinted_quad(PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB1555,
                     SELECT_TEXTURE_SIZE, SELECT_TEXTURE_SIZE,
                     select_cards_texture, 48.0f, 196.0f, 72.0f, 218.0f,
                     192.0f / 256.0f, v0, 204.0f / 256.0f,
                     v0 + 11.0f / 256.0f, 0xffffffff);
    draw_tinted_quad(PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB1555,
                     SELECT_TEXTURE_SIZE, SELECT_TEXTURE_SIZE,
                     select_cards_texture, 472.0f, 196.0f, 496.0f, 218.0f,
                     192.0f / 256.0f, v0 + 16.0f / 256.0f,
                     204.0f / 256.0f, v0 + 27.0f / 256.0f, 0xffffffff);
}

static void init_character_selection(character_select_t *selection) {
    memset(selection, 0, sizeof(*selection));
    selection->char0_x = 136;
    selection->char0_y = 72;
    selection->char0_scale = 0xf0;
    selection->char0_depth = 2;
    selection->char1_x = 200;
    selection->char1_y = 104;
    selection->char1_scale = 0x110;
    selection->char1_depth = 3;
}

static void start_title_transition(title_transition_t *transition) {
    memset(transition, 0, sizeof(*transition));
    transition->active = 1;
    transition->white = 1;
    transition->step = (int16_t)0x7f00;
}

/* Direct port of TitleScreen.cpp states 6 -> 7 -> 8 -> 9 -> 4.  The PC
   engine runs these signed-16-bit fade counters at 30 Hz; the Dreamcast draws
   at 60 Hz, so one logic tick is performed every two rendered frames. */
static int update_title_transition(title_transition_t *transition) {
    uint16_t wrapped;

    if(!transition->active)
        return 0;
    if((++transition->render_frame & 1) != 0)
        return 0;

    transition->alpha = (uint8_t)((uint16_t)transition->value >> 7);
    wrapped = (uint16_t)transition->value + (uint16_t)transition->step;
    transition->value = (int16_t)wrapped;
    if(transition->value >= 0)
        return 0;

    ++transition->phase;
    switch(transition->phase) {
    case 1:
        transition->value = 0x7fff;
        transition->step = (int16_t)0xc000;
        break;
    case 2:
        transition->value = 0x7fff;
        transition->step = (int16_t)0x8000;
        break;
    case 3:
        transition->value = 0x7fff;
        transition->step = (int16_t)0xf800;
        break;
    case 4:
        transition->value = 0;
        transition->step = (int16_t)0x0270;
        transition->alpha = 0;
        transition->white = 0;
        break;
    default:
        transition->active = 0;
        transition->alpha = 255;
        transition->white = 0;
        return 1;
    }
    return 0;
}

static void begin_character_swap(character_select_t *selection,
                                 int direction) {
    selection->animation_state = 1;
    selection->animation_substate = 0;
    selection->swap_direction = direction;
    selection->animation_timer = 8;
    audio_mixer_play(AUDIO_BUS_EFFECT, select_move_sound);

    if(selection->swap_direction == selection->selected) {
        selection->char0_acc_x = 2;
        selection->char0_acc_y = 1;
    }
    else {
        selection->char0_acc_x = -2;
        selection->char0_acc_y = -1;
    }
    selection->char0_vel_x = 0;
    selection->char0_vel_y = 0;
    selection->char1_acc_x = -selection->char0_acc_x;
    selection->char1_acc_y = -selection->char0_acc_y;
    selection->char1_vel_x = 0;
    selection->char1_vel_y = 0;
}

static void update_swap_velocity(character_select_t *selection) {
    selection->char0_vel_x += selection->char0_acc_x;
    selection->char0_vel_y += selection->char0_acc_y;
    selection->char1_vel_x += selection->char1_acc_x;
    selection->char1_vel_y += selection->char1_acc_y;
}

static void update_character_swap(character_select_t *selection) {
    --selection->animation_timer;

    if(selection->animation_substate == 0) {
        if(selection->animation_timer == 0) {
            selection->animation_substate = 1;
            selection->char0_vel_x += selection->char0_acc_x;
            selection->char0_vel_y += selection->char0_acc_y;
            selection->char1_vel_x += selection->char1_acc_x;
            selection->char1_vel_y += selection->char1_acc_y;
            selection->animation_timer =
                (selection->swap_direction ^ 1) << 2;
        }
        else {
            update_swap_velocity(selection);
        }
    }
    if(selection->animation_substate == 1) {
        if(selection->animation_timer == 0) {
            selection->animation_substate = 2;
            selection->animation_timer = 15;
            selection->char0_acc_x = -selection->char0_acc_x;
            selection->char0_acc_y = -selection->char0_acc_y;
            selection->char1_acc_x = -selection->char1_acc_x;
            selection->char1_acc_y = -selection->char1_acc_y;
        }
    }

    if(selection->animation_substate == 2 ||
       selection->animation_substate == 3) {
        if(selection->animation_substate == 2 &&
           selection->char0_vel_x == 0) {
            selection->animation_substate = 3;
            selection->char0_depth ^= 1;
            selection->char1_depth ^= 1;
        }
        if(selection->selected == 0) {
            selection->char0_scale += 2;
            selection->char1_scale -= 2;
        }
        else {
            selection->char1_scale += 2;
            selection->char0_scale -= 2;
        }
        if(selection->animation_timer == 0) {
            selection->animation_substate = 4;
            selection->char0_vel_x += selection->char0_acc_x;
            selection->char0_vel_y += selection->char0_acc_y;
            selection->char1_vel_x += selection->char1_acc_x;
            selection->char1_vel_y += selection->char1_acc_y;
            selection->animation_timer = selection->swap_direction << 2;
        }
        else {
            update_swap_velocity(selection);
        }
    }

    if(selection->animation_substate == 4 &&
       selection->animation_timer == 0) {
        selection->animation_substate = 5;
        selection->animation_timer = 7;
        selection->char0_acc_x = -selection->char0_acc_x;
        selection->char0_acc_y = -selection->char0_acc_y;
        selection->char1_acc_x = -selection->char1_acc_x;
        selection->char1_acc_y = -selection->char1_acc_y;
    }
    if(selection->animation_substate == 5) {
        if(selection->animation_timer == 0) {
            selection->animation_state = 0;
            selection->selected ^= 1;
        }
        update_swap_velocity(selection);
    }

    selection->char0_x += selection->char0_vel_x;
    selection->char0_y += selection->char0_vel_y;
    selection->char1_x += selection->char1_vel_x;
    selection->char1_y += selection->char1_vel_y;
}

static void draw_character_selection(const character_select_t *selection,
                                     int frame) {
    if(selection->char0_depth > selection->char1_depth) {
        draw_character_card(0, selection->char0_x, selection->char0_y,
                            selection->char0_scale);
        draw_character_shadow(selection->char0_x, selection->char0_y,
                              selection->char0_scale);
        draw_character_card(1, selection->char1_x, selection->char1_y,
                            selection->char1_scale);
    }
    else {
        draw_character_card(1, selection->char1_x, selection->char1_y,
                            selection->char1_scale);
        draw_character_shadow(selection->char1_x, selection->char1_y,
                              selection->char1_scale);
        draw_character_card(0, selection->char0_x, selection->char0_y,
                            selection->char0_scale);
    }
    if(selection->animation_state == 0)
        draw_selection_cursor(frame);
}

static uint32_t controller_buttons(void) {
    maple_device_t *controller = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
    cont_state_t *state = controller ? maple_dev_status(controller) : NULL;
    return state ? state->buttons : 0;
}

static void wait_for_start_release(void) {
    while(controller_buttons() & CONT_START)
        thd_pass();
}

static void play_movie(const char *path) {
    printf("RE1DC: playing %s\n", path);
    /* VideoPlayback.cpp waits 100 menu-rate updates before accepting skip. */
    if(roq_movie_play(path, 22050, 10.0, 100.0 / 60.0, CONT_START) < 0)
        printf("RE1DC: movie playback failed for %s\n", path);
    wait_for_start_release();
}

static void play_prologue(int selected_character) {
    const char *video = selected_character ? "/cd/pu_j.roq"
                                           : "/cd/pu_c.roq";
    printf("RE1DC: playing %s prologue\n",
           selected_character ? "Jill" : "Chris");
    if(roq_movie_play(video, 22050, 10.0, 100.0 / 60.0, CONT_START) < 0)
        printf("RE1DC: prologue playback failed for %s\n", video);
    wait_for_start_release();
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    printf("RE1DC: original-data startup bring-up\n");

    /* The model textures use 1-bit cutout alpha. Enable the punch-through
       list so their depth buffer can resolve overlapping body parts. */
    const pvr_init_params_t pvr_params = {
        { PVR_BINSIZE_16, PVR_BINSIZE_0, PVR_BINSIZE_16,
          PVR_BINSIZE_0, PVR_BINSIZE_16 },
        512 * 1024, 0, 0, 0, 3, 0
    };
    if(pvr_init(&pvr_params) != 0)
        return 1;
    snd_stream_init();

    /* Mirrors LogosScreen.cpp followed by TitleScreen.cpp's first-run FMV. */
    play_movie("/cd/capcom.roq");
    play_movie("/cd/ou.roq");

    if(audio_mixer_init() != 0) {
        printf("RE1DC: persistent audio mixer failed to start\n");
        return 1;
    }

    if(load_title_texture() != 0 || load_prompt_texture() != 0 ||
       load_selection_textures() != 0) {
        printf("RE1DC: startup texture load failed\n");
        return 1;
    }

    evil_voice = audio_mixer_load_clip("/cd/evil01.pcm");
    if(!evil_voice)
        printf("RE1DC: Evil01 title voice failed to load\n");
    select_move_sound = audio_mixer_load_clip("/cd/select06.pcm");
    if(!select_move_sound)
        printf("RE1DC: Select06 movement sound failed to load\n");
    select_confirm_sound = audio_mixer_load_clip("/cd/select05.pcm");
    if(!select_confirm_sound)
        printf("RE1DC: Select05 confirmation sound failed to load\n");

    screen_id_t screen = SCREEN_TITLE;
    title_transition_t title_transition;
    character_select_t character_selection;
    int title_mode = 0;
    int selection = 1;
    int confirmed = 0;
    int selection_frame = 0;
    uint32_t previous_buttons = controller_buttons();
    memset(&title_transition, 0, sizeof(title_transition));
    init_character_selection(&character_selection);

    for(;;) {
        uint32_t buttons = controller_buttons();
        uint32_t pressed = buttons & ~previous_buttons;
        previous_buttons = buttons;

        if(screen == SCREEN_TITLE) {
            if(!title_mode && (pressed & (CONT_START | CONT_A))) {
                /* The original first press enters NEW GAME / LOAD GAME silently. */
                title_mode = 1;
                printf("RE1DC: title prompt accepted; menu opened\n");
            }
            else if(title_mode && !confirmed &&
                    (pressed & (CONT_DPAD_UP | CONT_DPAD_DOWN))) {
                selection = selection == 1 ? 2 : 1;
            }
            else if(title_mode && !confirmed &&
                    (pressed & (CONT_START | CONT_A))) {
                /* TitleScreen.cpp plays BANK_TITLE entry Evil01 here. */
                audio_mixer_play(AUDIO_BUS_VOICE, evil_voice);
                if(selection == 1) {
                    confirmed = 1;
                    start_title_transition(&title_transition);
                    printf("RE1DC: NEW GAME confirmed; opening character select\n");
                }
                else {
                    printf("RE1DC: LOAD GAME is outside this milestone\n");
                }
            }

            if(confirmed && update_title_transition(&title_transition)) {
                    init_character_selection(&character_selection);
                    screen = SCREEN_CHARACTER_SELECT;
                    selection_frame = 0;
            }

            pvr_wait_ready();
            pvr_scene_begin();
            pvr_list_begin(PVR_LIST_OP_POLY);
            draw_title();
            pvr_list_finish();
            pvr_list_begin(PVR_LIST_TR_POLY);
            draw_title_text(title_mode ? selection : 0);
            if(confirmed) {
                draw_solid_quad(PVR_LIST_TR_POLY, 0.0f, 0.0f, 640.0f,
                                480.0f,
                                ((uint32_t)title_transition.alpha << 24) |
                                (title_transition.white ? 0x00ffffff : 0));
            }
            pvr_list_finish();
            pvr_scene_finish();
            continue;
        }

        if(screen == SCREEN_CHARACTER_SELECT) {
            int draw_selection_art;
            ++selection_frame;
            if(character_selection.fade_in_frame < SELECT_FADE_IN_FRAMES)
                ++character_selection.fade_in_frame;

            if(character_selection.animation_state == 1) {
                update_character_swap(&character_selection);
            }
            else if(character_selection.animation_state == 0 &&
                    character_selection.fade_in_frame >=
                        SELECT_FADE_IN_FRAMES) {
                if(pressed & (CONT_DPAD_LEFT | CONT_DPAD_RIGHT)) {
                    begin_character_swap(
                        &character_selection,
                        (pressed & CONT_DPAD_RIGHT) != 0 ? 1 : 0);
                }
                else if(pressed & (CONT_START | CONT_A)) {
                    character_selection.animation_state = 2;
                    character_selection.confirm_frame = 0;
                    audio_mixer_play(AUDIO_BUS_VOICE, select_confirm_sound);
                    printf("RE1DC: %s selected; running original handoff timing\n",
                           character_selection.selected ? "Jill" : "Chris");
                }
                else if(pressed & CONT_B) {
                    audio_mixer_stop(AUDIO_BUS_VOICE);
                    screen = SCREEN_TITLE;
                    title_mode = 1;
                    selection = 1;
                    confirmed = 0;
                    continue;
                }
            }
            else if(character_selection.animation_state == 2) {
                ++character_selection.confirm_frame;
                if(character_selection.confirm_frame >=
                   SELECT_CONFIRM_FRAMES) {
                    audio_mixer_stop(AUDIO_BUS_VOICE);
                    printf("RE1DC: game-start handoff reached for %s\n",
                           character_selection.selected ? "Jill" : "Chris");
                    play_prologue(character_selection.selected);
                    for(int camera_id = 0; camera_id < 8; ++camera_id) {
                        char path[32];
                        snprintf(path, sizeof(path), "/cd/rc106%d.pix",
                                 camera_id);
                        if(load_rgb555_background(
                                path, &first_room_textures[camera_id]) != 0)
                            printf("RE1DC: room camera %d load failed\n",
                                   camera_id);
                    }
                    /* Load the selected scenario's speech before starting
                       its frame clock. No disc I/O happens at a voice cue. */
                    int first_voice = character_selection.selected ? 0x19 : 0;
                    int voice_count = character_selection.selected ? 5 : 6;
                    for(int i = 0; i < voice_count; ++i) {
                        int id = first_voice + i;
                        char path[32];
                        snprintf(path, sizeof(path), "/cd/voice_%02x.pcm", id);
                        room_voice[id] = audio_mixer_load_clip(path);
                        if(!room_voice[id])
                            printf("RE1DC: opening voice %02x failed to load\n", id);
                    }
                    const int footstep_ids[] = {39, 40, 42, 43};
                    for(unsigned i = 0; i < sizeof(footstep_ids) /
                                                 sizeof(footstep_ids[0]); ++i) {
                        int id = footstep_ids[i];
                        char path[32];
                        snprintf(path, sizeof(path),
                                 "/cd/room_sfx_%02d.pcm", id);
                        room_sfx[id] = audio_mixer_load_clip(path);
                        if(!room_sfx[id])
                            printf("RE1DC: opening room SFX %02d failed to load\n", id);
                    }
                    if(scene_preview_load(character_selection.selected) != 0)
                        printf("RE1DC: character preview failed to load\n");
                    if(inspect_character_model(
                            character_selection.selected ? "/cd/char11.emd"
                                                         : "/cd/char10.emd") != 0)
                        printf("RE1DC: selected character model validation failed\n");
                    if(inspect_character_model(
                            character_selection.selected ? "/cd/em1022.emd"
                                                         : "/cd/em1021.emd") != 0)
                        printf("RE1DC: companion model validation failed\n");
                    if(inspect_character_model("/cd/em1024.emd") != 0)
                        printf("RE1DC: Wesker model validation failed\n");
                    /* Start the 33 ms event clock only after every disc read
                       and model check, immediately before the first frame. */
                    scene_preview_restart();
                    screen = SCREEN_GAME_START_HANDOFF;
                }
            }
            draw_selection_art =
                character_selection.animation_state != 2 ||
                character_selection.confirm_frame < 128;

            pvr_wait_ready();
            pvr_scene_begin();
            pvr_list_begin(PVR_LIST_OP_POLY);
            if(draw_selection_art) {
                draw_quad(PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565,
                          TITLE_TEXTURE_WIDTH, TITLE_TEXTURE_HEIGHT,
                          select_background_texture, 0.0f, 0.0f, 640.0f,
                          480.0f, 0.0f, 0.0f,
                          (float)TITLE_SOURCE_WIDTH / TITLE_TEXTURE_WIDTH,
                          (float)TITLE_SOURCE_HEIGHT / TITLE_TEXTURE_HEIGHT);
            }
            else {
                draw_solid_quad(PVR_LIST_OP_POLY, 0.0f, 0.0f, 640.0f,
                                480.0f, 0xff000000);
            }
            pvr_list_finish();
            pvr_list_begin(PVR_LIST_TR_POLY);
            if(draw_selection_art)
                draw_character_selection(&character_selection,
                                         selection_frame);
            if(character_selection.fade_in_frame < SELECT_FADE_IN_FRAMES) {
                uint32_t alpha =
                    (uint32_t)((SELECT_FADE_IN_FRAMES -
                                character_selection.fade_in_frame) * 255 /
                               SELECT_FADE_IN_FRAMES);
                draw_solid_quad(PVR_LIST_TR_POLY, 0.0f, 0.0f, 640.0f,
                                480.0f, alpha << 24);
            }
            if(character_selection.animation_state == 2) {
                uint32_t alpha = 0;
                if(character_selection.confirm_frame < 128) {
                    alpha = (uint32_t)(character_selection.confirm_frame *
                                       255 / 128);
                }
                else if(character_selection.confirm_frame < 256) {
                    alpha = (uint32_t)((256 -
                                        character_selection.confirm_frame) *
                                       255 / 128);
                }
                if(alpha) {
                    draw_solid_quad(PVR_LIST_TR_POLY, 0.0f, 0.0f, 640.0f,
                                    480.0f, (alpha << 24) | 0x00ffffff);
                }
            }
            pvr_list_finish();
            pvr_scene_finish();
            continue;
        }

        if(pressed & CONT_Y) {
            first_room_point_sampling = !first_room_point_sampling;
            printf("RE1DC: room sampling %s\n",
                   first_room_point_sampling ? "point (PC-style)"
                                             : "bilinear (old Dreamcast)");
        }
        if(pressed & CONT_X) {
            audio_mixer_stop(AUDIO_BUS_VOICE);
            for(int bus = AUDIO_BUS_EFFECT; bus <= AUDIO_BUS_EFFECT_3; ++bus)
                audio_mixer_stop(bus);
            scene_preview_report_timing();
            scene_preview_restart();
            audio_mixer_report();
            printf("RE1DC: replaying opening room sequence\n");
        }
        if(!scene_preview_advance(audio_mixer_bus_busy(AUDIO_BUS_VOICE))) {
            /* One sequential PC event update per 33 ms, with no pose skips.
               Speech may hold the captured PC voice-wait boundary. */
            thd_sleep(1);
            continue;
        }
        int voice_cue = scene_preview_take_voice_cue();
        if(voice_cue != -3) {
            if(voice_cue >= 0 && voice_cue < 256 && room_voice[voice_cue])
                audio_mixer_play(AUDIO_BUS_VOICE, room_voice[voice_cue]);
            else
                audio_mixer_stop(AUDIO_BUS_VOICE);
        }
        for(int slot = 0; slot < 2; ++slot) {
            int sfx_cue = scene_preview_take_sfx_cue(slot);
            if(sfx_cue >= 0 && sfx_cue < 48 && room_sfx[sfx_cue]) {
                int bus = AUDIO_BUS_EFFECT + (room_sfx_channel++ & 3);
                audio_mixer_play(bus, room_sfx[sfx_cue]);
            }
        }
        int camera_id = scene_preview_current_camera();
        /* Full sequences use the PC event VM's captured poses and camera.
           If no verified replay is staged, the old short preview remains. */
        pvr_wait_ready();
        pvr_scene_begin();
        pvr_list_begin(PVR_LIST_OP_POLY);
        if(first_room_textures[camera_id])
            draw_quad_filtered(
                PVR_LIST_OP_POLY, PVR_TXRFMT_RGB565,
                TITLE_TEXTURE_WIDTH, TITLE_TEXTURE_HEIGHT,
                first_room_textures[camera_id], 0.0f, 0.0f, 640.0f, 480.0f,
                0.0f, 0.0f,
                (float)TITLE_SOURCE_WIDTH / TITLE_TEXTURE_WIDTH,
                (float)TITLE_SOURCE_HEIGHT / TITLE_TEXTURE_HEIGHT,
                first_room_point_sampling ? PVR_FILTER_NEAREST
                                          : PVR_FILTER_BILINEAR);
        else
            draw_solid_quad(PVR_LIST_OP_POLY, 0.0f, 0.0f, 640.0f, 480.0f,
                            0xff000000);
        pvr_list_finish();
        pvr_list_begin(PVR_LIST_TR_POLY);
        scene_preview_draw_shadows();
        pvr_list_finish();
        pvr_list_begin(PVR_LIST_PT_POLY);
        scene_preview_draw_models();
        scene_preview_draw_overlays(camera_id);
        pvr_list_finish();
        pvr_scene_finish();
    }
}
