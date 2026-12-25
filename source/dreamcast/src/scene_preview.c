#include <kos.h>
#include <dc/pvr.h>
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "scene_preview.h"

typedef struct {
    float x, y, depth, u, v;
} scene_vertex_t;

typedef struct {
    uint8_t texture_id;
    uint8_t pad[3];
    scene_vertex_t vertex[3];
} scene_triangle_t;

typedef struct {
    int16_t x, y;
    uint16_t width, height, u, v, depth, flags;
} scene_overlay_t;

typedef struct {
    int16_t xyz[3][3];
    int16_t normal[3][3];
    uint8_t uv[3][2];
    uint8_t page, bone;
} live_triangle_t;

typedef struct {
    live_triangle_t *triangles;
    uint32_t count;
} live_model_t;

typedef struct {
    int16_t m[3][3], pad;
    int32_t t[3];
} live_matrix_t;
_Static_assert(sizeof(live_matrix_t) == 32, "PSYQ MATRIX layout mismatch");

typedef struct {
    float from[3], fov;
    float pc_rotation[3][3];
} live_camera_t;

typedef struct {
    int32_t position[3];
    uint8_t color[3];
    uint16_t type, radius;
} live_light_t;

#define LIVE_JOINTS 15
#define LIVE_PREFIX_SIZE 24
#define LIVE_ACTOR_OFFSET LIVE_PREFIX_SIZE
#define LIVE_MATRIX_OFFSET (LIVE_ACTOR_OFFSET + 3 * 16)
#define LIVE_RECORD_SIZE (LIVE_MATRIX_OFFSET + 3 * LIVE_JOINTS * 32)
static uint8_t *live_frames;
static uint8_t *live_file;
static uint32_t live_frame_count;
static live_model_t live_models[3];
static live_model_t live_jill_weapon;
static live_camera_t live_cameras[8];
static live_light_t live_lights[3];
static float live_ambient[3];
static int live_pending_voice = -3;
static int live_pending_sfx[2] = {-1, -1};

#define ROOM_MASK_CAMERAS 7
static scene_overlay_t *overlays[ROOM_MASK_CAMERAS];
static uint32_t overlay_count[ROOM_MASK_CAMERAS];
static pvr_ptr_t overlay_textures[ROOM_MASK_CAMERAS];

static pvr_ptr_t textures[4];
static scene_triangle_t *triangles;
static uint32_t triangle_count;
static uint32_t frame_count;
static uint32_t current_frame;
static uint32_t slow_updates;
static uint32_t max_step_ms;
static uint32_t voice_waits;
static uint32_t idle_polls;
static int frame_dirty;
static uint8_t frame_camera[64];
static uint64_t scene_last_update_ms;
static uint64_t scene_origin_ms;
static int texture_count;

static uint16_t le16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t le64(const uint8_t *p) {
    return (uint64_t)le32(p) | ((uint64_t)le32(p + 4) << 32);
}

static const uint8_t *live_frame(uint32_t index) {
    return live_frames + index * LIVE_RECORD_SIZE;
}

static void scene_preview_unload(void) {
    free(triangles);
    triangles = NULL;
    free(live_file);
    live_file = NULL;
    live_frames = NULL;
    live_frame_count = 0;
    live_pending_voice = -3;
    live_pending_sfx[0] = live_pending_sfx[1] = -1;
    for(int i = 0; i < 3; ++i) {
        free(live_models[i].triangles);
        live_models[i].triangles = NULL;
        live_models[i].count = 0;
    }
    free(live_jill_weapon.triangles);
    live_jill_weapon.triangles = NULL;
    live_jill_weapon.count = 0;
    triangle_count = 0;
    frame_count = 0;
    current_frame = 0;
    frame_dirty = 0;
    slow_updates = max_step_ms = voice_waits = idle_polls = 0;
    memset(frame_camera, 0, sizeof(frame_camera));
    scene_last_update_ms = 0;
    scene_origin_ms = 0;
    for(int i = 0; i < 4; ++i) {
        if(textures[i]) pvr_mem_free(textures[i]);
        textures[i] = NULL;
    }
    for(int i = 0; i < ROOM_MASK_CAMERAS; ++i) {
        free(overlays[i]);
        overlays[i] = NULL;
        overlay_count[i] = 0;
        if(overlay_textures[i]) pvr_mem_free(overlay_textures[i]);
        overlay_textures[i] = NULL;
    }
    texture_count = 0;
}

static int load_overlays(int camera_id) {
    char path[64];
    uint8_t header[8];
    uint16_t *pixels = memalign(32, 256 * 256 * 2);
    if(!pixels) return -1;
    snprintf(path, sizeof(path), "/cd/osp106%d.argb1555", camera_id);
    FILE *file = fopen(path, "rb");
    if(!file || fread(pixels, 2, 256 * 256, file) != 256 * 256) {
        if(file) fclose(file);
        free(pixels);
        return -1;
    }
    fclose(file);
    overlay_textures[camera_id] = pvr_mem_malloc(256 * 256 * 2);
    if(!overlay_textures[camera_id]) {
        free(pixels);
        return -1;
    }
    pvr_txr_load_ex(pixels, overlay_textures[camera_id], 256, 256,
                    PVR_TXRLOAD_16BPP);
    free(pixels);
    snprintf(path, sizeof(path), "/cd/osp106%d.ovl", camera_id);
    file = fopen(path, "rb");
    if(!file || fread(header, 1, sizeof(header), file) != sizeof(header) ||
       memcmp(header, "ROVL", 4) != 0) {
        if(file) fclose(file);
        return -1;
    }
    overlay_count[camera_id] = (uint32_t)header[4] |
                               ((uint32_t)header[5] << 8) |
                               ((uint32_t)header[6] << 16) |
                               ((uint32_t)header[7] << 24);
    if(overlay_count[camera_id] > 255) {
        fclose(file);
        return -1;
    }
    overlays[camera_id] = malloc(overlay_count[camera_id] *
                                 sizeof(scene_overlay_t));
    if(!overlays[camera_id] ||
       fread(overlays[camera_id], sizeof(scene_overlay_t),
             overlay_count[camera_id], file) != overlay_count[camera_id]) {
        fclose(file);
        return -1;
    }
    fclose(file);
    return 0;
}

static int load_texture(const char *name, int index) {
    char path[64];
    const int shadow = index == 3;
    const size_t bytes = shadow ? 32 * 32 * 2 : 256 * 256 * 2;
    uint16_t *pixels = memalign(32, bytes);
    if(!pixels) return -1;
    snprintf(path, sizeof(path), "/cd/%s.%s", name,
             shadow ? "argb4444" : "argb1555");
    FILE *file = fopen(path, "rb");
    if(!file || fread(pixels, 1, bytes, file) != bytes) {
        if(file) fclose(file);
        free(pixels);
        return -1;
    }
    fclose(file);
    textures[index] = pvr_mem_malloc(bytes);
    if(!textures[index]) {
        free(pixels);
        return -1;
    }
    pvr_txr_load_ex(pixels, textures[index], shadow ? 32 : 256,
                    shadow ? 32 : 256, PVR_TXRLOAD_16BPP);
    free(pixels);
    return 0;
}

static int load_file_bytes(const char *path, uint8_t **data_out,
                           size_t *size_out) {
    FILE *file = fopen(path, "rb");
    if(!file) return -1;
    if(fseek(file, 0, SEEK_END) != 0) { fclose(file); return -1; }
    long bytes = ftell(file);
    if(bytes <= 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return -1;
    }
    uint8_t *data = malloc((size_t)bytes);
    if(!data || fread(data, 1, (size_t)bytes, file) != (size_t)bytes) {
        free(data);
        fclose(file);
        return -1;
    }
    fclose(file);
    *data_out = data;
    *size_out = (size_t)bytes;
    return 0;
}

static int load_live_model(const char *name, live_model_t *model, int weapon) {
    char path[48];
    snprintf(path, sizeof(path), "/cd/%s.%s", name,
             weapon ? "tmd" : "emd");
    uint8_t *data = NULL;
    size_t size = 0;
    if(load_file_bytes(path, &data, &size) != 0) return -1;
    int result = -1;
    if(size < 32) goto done;
    uint32_t mesh = weapon ? 0 : le32(data + size - 8);
    if((size_t)mesh + 12 > size ||
       (weapon && le32(data) != 0x41)) goto done;
    uint32_t objects = le32(data + mesh + 8);
    if(objects < (weapon ? 1u : LIVE_JOINTS) || objects > 64 ||
       (size_t)mesh + 12 + (size_t)objects * 28 > size) goto done;
    uint32_t base = mesh + 12;
    int bones = weapon ? 1 : LIVE_JOINTS;
    uint32_t total = 0;
    for(int bone = 0; bone < bones; ++bone)
        total += le32(data + base + bone * 28 + 20);
    if(total == 0 || total > 4096) goto done;
    model->triangles = malloc(total * sizeof(live_triangle_t));
    if(!model->triangles) goto done;
    model->count = total;
    uint32_t out = 0;
    for(int bone = 0; bone < bones; ++bone) {
        const uint8_t *entry = data + base + bone * 28;
        uint32_t vertex_offset = le32(entry);
        uint32_t vertex_count = le32(entry + 4);
        uint32_t normal_offset = le32(entry + 8);
        uint32_t normal_count = le32(entry + 12);
        uint32_t triangle_offset = le32(entry + 16);
        uint32_t triangle_count = le32(entry + 20);
        if((size_t)base + vertex_offset + (size_t)vertex_count * 8 > size ||
           (size_t)base + normal_offset + (size_t)normal_count * 8 > size ||
           (size_t)base + triangle_offset + (size_t)triangle_count * 28 > size)
            goto done;
        for(uint32_t t = 0; t < triangle_count; ++t) {
            const uint8_t *source = data + base + triangle_offset + t * 28;
            live_triangle_t *triangle = &model->triangles[out++];
            /* PC LoadCharacterWeaponTmd mounts WS212 at hand joint 14. */
            triangle->bone = (uint8_t)(weapon ? 14 : bone);
            triangle->page = le16(source + 10) & 1;
            for(int corner = 0; corner < 3; ++corner) {
                uint16_t normal = le16(source + 16 + corner * 4);
                uint16_t vertex = le16(source + 18 + corner * 4);
                if(vertex >= vertex_count || normal >= normal_count) goto done;
                const uint8_t *point = data + base + vertex_offset + vertex * 8;
                const uint8_t *direction =
                    data + base + normal_offset + normal * 8;
                for(int axis = 0; axis < 3; ++axis)
                    triangle->xyz[corner][axis] = (int16_t)le16(point + axis * 2);
                for(int axis = 0; axis < 3; ++axis)
                    triangle->normal[corner][axis] =
                        (int16_t)le16(direction + axis * 2);
                triangle->uv[corner][0] = source[4 + corner * 4];
                triangle->uv[corner][1] = source[5 + corner * 4];
            }
        }
    }
    result = 0;
done:
    free(data);
    return result;
}

static int load_live_cameras(int selected_character) {
    char path[48];
    snprintf(path, sizeof(path), "/cd/room106%d.rdt", selected_character);
    uint8_t *room = NULL;
    size_t size = 0;
    if(load_file_bytes(path, &room, &size) != 0) return -1;
    int result = -1;
    if(size < 0x94 + 8 * 0x2c || room[1] < 8) goto done;
    for(int axis = 0; axis < 3; ++axis) {
        uint16_t ambient = le16(room + 6 + axis * 2);
        if(ambient > 0x0fff) ambient = 0x1000;
        live_ambient[axis] = (float)((ambient * 255u) / 4096u) / 255.0f;
    }
    for(int i = 0; i < 3; ++i) {
        const uint8_t *record = room + 0x0c + i * 20;
        for(int axis = 0; axis < 3; ++axis) {
            live_lights[i].position[axis] =
                (int32_t)le32(record + axis * 4);
            live_lights[i].color[axis] = record[12 + axis];
        }
        live_lights[i].type = le16(record + 16);
        live_lights[i].radius = le16(record + 18);
    }
    for(int id = 0; id < 8; ++id) {
        const uint8_t *entry = room + 0x94 + id * 0x2c;
        live_camera_t *camera = &live_cameras[id];
        float direction[3];
        for(int axis = 0; axis < 3; ++axis) {
            camera->from[axis] = (float)(int32_t)le32(entry + 8 + axis * 4);
            direction[axis] = (float)(int32_t)le32(entry + 20 + axis * 4) -
                              camera->from[axis];
        }
        float length = sqrtf(direction[0] * direction[0] +
                             direction[1] * direction[1] +
                             direction[2] * direction[2]);
        float horizontal = sqrtf(direction[0] * direction[0] +
                                 direction[2] * direction[2]);
        if(length <= 0.0f || horizontal <= 0.0f) goto done;
        /* MatrixToCamera (PC GteMatrix.cpp:0x0040a680) works in the
           Y-flipped Marni/GTE frame. The earlier live renderer used a
           geometrically intuitive camera basis for *models*, but the
           PC transforms their Y-negated TMD vertices through this matrix.
           The difference grows on tilted cuts and rotating limbs. */
        float pc_rows[3][3] = {
            {direction[2] / horizontal, 0.0f,
             -direction[0] / horizontal},
            {direction[0] * direction[1] / (horizontal * length),
             horizontal / length,
             direction[1] * direction[2] / (horizontal * length)},
            {direction[0] / length, -direction[1] / length,
             direction[2] / length}
        };
        for(int row = 0; row < 3; ++row)
            for(int column = 0; column < 3; ++column)
                camera->pc_rotation[row][column] =
                    (float)(int16_t)(int)(pc_rows[row][column] * 4096.0f) /
                    4096.0f;
        camera->fov = (float)(int32_t)le32(entry + 40);
    }
    result = 0;
done:
    free(room);
    return result;
}

/* 0 = full original-event replay loaded, 1 = absent, -1 = invalid. */
static int load_live_opening(int selected_character, const char *names[3]) {
    char path[48];
    snprintf(path, sizeof(path), "/cd/opening_%s.rply",
             selected_character ? "jill" : "chris");
    FILE *probe = fopen(path, "rb");
    if(!probe) return 1;
    fclose(probe);
    uint8_t *data = NULL;
    size_t size = 0;
    if(load_file_bytes(path, &data, &size) != 0) return -1;
    if(size < 20 || memcmp(data, "RPLY", 4) != 0 ||
        le32(data + 4) != 4 || le32(data + 8) != (uint32_t)selected_character ||
       le32(data + 16) != LIVE_RECORD_SIZE) {
        free(data);
        return -1;
    }
    uint32_t count = le32(data + 12);
    if(count == 0 || count > 4000 || size != 20 + (size_t)count * LIVE_RECORD_SIZE) {
        free(data);
        return -1;
    }
    live_file = data;
    live_frames = data + 20;
    live_frame_count = count;
    for(uint32_t i = 0; i < count; ++i) {
        const uint8_t *frame = live_frame(i);
        int sfx0 = (int16_t)le16(frame + 6);
        int sfx1 = (int16_t)le16(frame + 8);
        if(frame[0] >= 8 || frame[4] > 64 || frame[5] > 1 ||
           (sfx0 != -1 && (sfx0 < 0 || sfx0 >= 48)) ||
           (sfx1 != -1 && (sfx1 < 0 || sfx1 >= 48))) return -1;
    }
    if(load_live_cameras(selected_character) != 0) return -1;
    for(int i = 0; i < 3; ++i)
        if(load_live_model(names[i], &live_models[i], 0) != 0) return -1;
    if(selected_character == 0 &&
       load_live_model("ws212", &live_jill_weapon, 1) != 0) return -1;
    frame_count = count;
    live_pending_voice = (int16_t)le16(live_frame(0) + 2);
    for(int slot = 0; slot < 2; ++slot)
        live_pending_sfx[slot] = (int16_t)le16(live_frame(0) + 6 + slot * 2);
    scene_last_update_ms = scene_origin_ms = timer_ms_gettime64();
    frame_dirty = 1;
    printf("RE1DC: %s original opening: %lu verified updates, live EMD poses\n",
           selected_character ? "Jill" : "Chris", (unsigned long)count);
    return 0;
}

int scene_preview_load(int selected_character) {
    const char *names[3] = {
        selected_character ? "char11" : "char10", "em1024",
        selected_character ? "em1022" : "em1021"
    };
    const char *scene = selected_character ? "/cd/scene1061.tri"
                                           : "/cd/scene1060.tri";
    scene_preview_unload();
    texture_count = 4;
    for(int i = 0; i < 3; ++i) {
        if(load_texture(names[i], i) != 0) {
            printf("RE1DC: model texture %s failed\n", names[i]);
            scene_preview_unload();
            return -1;
        }
    }
    if(load_texture("shadow", 3) != 0) {
        printf("RE1DC: ground-shadow texture failed\n");
        scene_preview_unload();
        return -1;
    }
    for(int camera_id = 0; camera_id < ROOM_MASK_CAMERAS; ++camera_id) {
        if(load_overlays(camera_id) != 0) {
            printf("RE1DC: camera %d original foreground mask failed\n",
                   camera_id);
            scene_preview_unload();
            return -1;
        }
    }
    int live_result = load_live_opening(selected_character, names);
    if(live_result == 0) return 0;
    if(live_result < 0) {
        printf("RE1DC: full opening replay is invalid\n");
        scene_preview_unload();
        return -1;
    }
    FILE *file = fopen(scene, "rb");
    uint8_t header[12];
    if(!file || fread(header, 1, sizeof(header), file) != sizeof(header) ||
       memcmp(header, "RE3A", 4) != 0) {
        if(file) fclose(file);
        scene_preview_unload();
        return -1;
    }
    frame_count = (uint32_t)header[4] | ((uint32_t)header[5] << 8) |
                  ((uint32_t)header[6] << 16) | ((uint32_t)header[7] << 24);
    triangle_count = (uint32_t)header[8] | ((uint32_t)header[9] << 8) |
                     ((uint32_t)header[10] << 16) | ((uint32_t)header[11] << 24);
    if(frame_count == 0 || frame_count > 64 ||
       triangle_count == 0 || triangle_count > 4096) {
        fclose(file);
        scene_preview_unload();
        return -1;
    }
    size_t total = (size_t)frame_count * triangle_count;
    triangles = malloc(total * sizeof(*triangles));
    if(!triangles ||
       fread(triangles, sizeof(*triangles), total, file) != total) {
        fclose(file);
        scene_preview_unload();
        return -1;
    }
    fclose(file);
    char camera_path[64];
    snprintf(camera_path, sizeof(camera_path), "/cd/scene106%d.cam",
             selected_character ? 1 : 0);
    file = fopen(camera_path, "rb");
    if(!file || fread(frame_camera, 1, frame_count, file) != frame_count) {
        if(file) fclose(file);
        scene_preview_unload();
        return -1;
    }
    fclose(file);
    for(uint32_t i = 0; i < frame_count; ++i) {
        if(frame_camera[i] >= 8) {
            scene_preview_unload();
            return -1;
        }
    }
    /* Start the playback clock only after the full baked stream is in RAM.
       GD-ROM/GDEMU reads can outlast this 48-update preview. */
    scene_last_update_ms = scene_origin_ms = timer_ms_gettime64();
    frame_dirty = 1;
    printf("RE1DC: opening EMD preview: %lu updates, %lu polygons/frame\n",
           (unsigned long)frame_count, (unsigned long)triangle_count);
    return 0;
}

int scene_preview_current_camera(void) {
    if(live_frames) return live_frame(current_frame)[0];
    return frame_camera[current_frame];
}

int scene_preview_advance(int voice_busy) {
    /* The PC main loop executes at most one event VM update every 33 ms.
       It resets its timer to the current time after a late update; it does
       not fast-forward the script to catch up. The older wall-clock index
       skipped poses and could silently discard all but the last voice cue. */
    if(frame_count == 0) return 0;
    if(frame_dirty) {
        frame_dirty = 0;
        return 1;
    }
    if(current_frame + 1 >= frame_count) {
        ++idle_polls;
        return 0;
    }
    uint64_t now = timer_ms_gettime64();
    uint64_t elapsed = now - scene_last_update_ms;
    if(elapsed < 33) {
        ++idle_polls;
        return 0;
    }
    /* PC event opcode F7 waits while MSF_VOICE_PLAYING is set. The trace
       records that flag. If Dreamcast audio is still finishing at the PC
       trace's first voice-inactive update, hold this pose rather than letting
       the next section run over the end of the line. */
    if(live_frames && voice_busy && live_frame(current_frame)[5] &&
       !live_frame(current_frame + 1)[5]) {
        ++voice_waits;
        scene_last_update_ms = now;
        return 0;
    }
    if(elapsed > 40) ++slow_updates;
    if(elapsed > max_step_ms) max_step_ms = (uint32_t)elapsed;
    scene_last_update_ms = now;
    ++current_frame;
    if(live_frames) {
        int cue = (int16_t)le16(live_frame(current_frame) + 2);
        if(cue != -1) live_pending_voice = cue;
        for(int slot = 0; slot < 2; ++slot)
            live_pending_sfx[slot] = (int16_t)le16(
                live_frame(current_frame) + 6 + slot * 2);
    }
    return 1;
}

void scene_preview_restart(void) {
    current_frame = 0;
    frame_dirty = 1;
    slow_updates = max_step_ms = voice_waits = idle_polls = 0;
    live_pending_sfx[0] = live_pending_sfx[1] = -1;
    if(live_frames) {
        live_pending_voice = (int16_t)le16(live_frame(0) + 2);
        for(int slot = 0; slot < 2; ++slot)
            live_pending_sfx[slot] = (int16_t)le16(live_frame(0) + 6 + slot * 2);
    }
    scene_last_update_ms = scene_origin_ms = timer_ms_gettime64();
}

void scene_preview_report_timing(void) {
    uint64_t actual_ms = scene_origin_ms
        ? timer_ms_gettime64() - scene_origin_ms : 0;
    printf("RE1DC event replay: frame %lu/%lu, actual %lu ms vs PC nominal %lu ms, %lu slow updates (>40 ms), max step %lu ms, %lu voice waits, %lu idle polls\n",
           (unsigned long)current_frame, (unsigned long)frame_count,
           (unsigned long)actual_ms, (unsigned long)(current_frame * 33),
           (unsigned long)slow_updates, (unsigned long)max_step_ms,
           (unsigned long)voice_waits,
           (unsigned long)idle_polls);
}

int scene_preview_take_voice_cue(void) {
    int cue = live_pending_voice;
    live_pending_voice = -3;
    return cue;
}

int scene_preview_take_sfx_cue(int slot) {
    if(slot < 0 || slot >= 2) return -1;
    int cue = live_pending_sfx[slot];
    live_pending_sfx[slot] = -1;
    return cue;
}

static void scene_preview_draw_list(int shadow_pass) {
    if(!triangles) return;
    int current_texture = -1;
    const scene_triangle_t *frame = triangles + current_frame * triangle_count;
    for(uint32_t i = 0; i < triangle_count; ++i) {
        const scene_triangle_t *triangle = &frame[i];
        int texture = triangle->texture_id;
        if(texture >= texture_count) continue;
        if((texture == 3) != shadow_pass) continue;
        if(texture != current_texture) {
            pvr_poly_cxt_t context;
            pvr_poly_hdr_t header;
            int shadow = texture == 3;
            pvr_poly_cxt_txr(&context, shadow ? PVR_LIST_TR_POLY
                                              : PVR_LIST_PT_POLY,
                             shadow ? PVR_TXRFMT_ARGB4444 : PVR_TXRFMT_ARGB1555,
                             shadow ? 32 : 256, shadow ? 32 : 256,
                             textures[texture], shadow ? PVR_FILTER_BILINEAR
                                                       : PVR_FILTER_NEAREST);
            context.gen.culling = PVR_CULLING_NONE;
            context.gen.alpha = PVR_ALPHA_ENABLE;
            if(shadow) {
                context.blend.src = PVR_BLEND_SRCALPHA;
                context.blend.dst = PVR_BLEND_INVSRCALPHA;
                context.depth.comparison = PVR_DEPTHCMP_ALWAYS;
                context.depth.write = PVR_DEPTHWRITE_DISABLE;
            }
            else {
                /* ARGB1555 has only cutout alpha. Punch-through depth tests
                   prevent rear limbs and faces covering nearer ones. PVR Z
                   is reciprocal eye-space depth; the room backdrop is Z=1. */
                context.depth.comparison = PVR_DEPTHCMP_GREATER;
                context.depth.write = PVR_DEPTHWRITE_ENABLE;
            }
            pvr_poly_compile(&header, &context);
            pvr_prim(&header, sizeof(header));
            current_texture = texture;
        }
        for(int corner = 0; corner < 3; ++corner) {
            const scene_vertex_t *source = &triangle->vertex[corner];
            pvr_vertex_t vertex;
            vertex.flags = corner == 2 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
            vertex.x = source->x;
            vertex.y = source->y;
            vertex.z = shadow_pass ? 1.1f : 100000.0f / source->depth;
            vertex.u = source->u;
            vertex.v = source->v;
            vertex.argb = 0xffffffff;
            vertex.oargb = 0;
            pvr_prim(&vertex, sizeof(vertex));
        }
    }
}

/* Project a camera-space point prepared by the PC model transform below. */
static int live_project_model(const live_camera_t *camera,
                              const float view[3], float output[3]) {
    if(view[2] <= 64.0f) return -1;
    float scale = camera->fov * 2.0f / view[2];
    output[0] = 320.0f + scale * view[0];
    output[1] = 240.0f - scale * view[1];
    output[2] = 100000.0f / view[2];
    return 0;
}

typedef struct {
    float world[3], u, v, depth, color[3];
} live_clip_vertex_t;

typedef struct {
    float direction[3][3];
    float color[3][3];
} live_entity_lights_t;

/* update_entity_lighting (PC TmdRenderer.cpp:0x00481660), followed by
   FUN_0040ac80 (GteMatrix.cpp:0x0040ac80). Room 106 uses three point lights.
   Keep the colour clamp and 12-bit direction quantisation of the PC path. */
static void live_prepare_lights(const uint8_t *actor_position,
                                live_entity_lights_t *out) {
    float actor[3];
    for(int axis = 0; axis < 3; ++axis)
        actor[axis] = (float)(int32_t)le32(actor_position + axis * 4);
    for(int i = 0; i < 3; ++i) {
        const live_light_t *source = &live_lights[i];
        float delta[3];
        for(int axis = 0; axis < 3; ++axis)
            delta[axis] = source->type == 0
                ? actor[axis] - (float)source->position[axis]
                : (float)source->position[axis];
        int attenuation = source->radius;
        if(source->type == 0) {
            int horizontal = (int)sqrtf(delta[0] * delta[0] +
                                        delta[2] * delta[2]);
            attenuation -= horizontal;
            if(attenuation < 0) attenuation = 0;
        }
        float length = sqrtf(delta[0] * delta[0] +
                             delta[1] * delta[1] + delta[2] * delta[2]);
        if(length < 1.0f) length = 1.0f;
        for(int axis = 0; axis < 3; ++axis) {
            float component = axis == 1 ? -delta[axis] : delta[axis];
            out->direction[i][axis] =
                (float)(int)(component / length * 4096.0f) / 4096.0f;
            int channel = source->color[axis];
            if(source->type == 0)
                channel = source->radius
                    ? channel * attenuation / source->radius : 0;
            if(channel > 128) channel = 128;
            out->color[i][axis] = (float)channel / 128.0f;
        }
    }
}

/* TmdComputeLight (PC TmdRenderer.cpp): transform each source TMD normal by
   its joint matrix, add ambient plus three diffuse lights, clamp to white. */
static void live_vertex_light(const live_entity_lights_t *lights,
                              const live_matrix_t *matrix,
                              const int16_t normal[3], float out[3]) {
    float local[3] = {(float)normal[0] / 4096.0f,
                      -(float)normal[1] / 4096.0f,
                      (float)normal[2] / 4096.0f};
    float rotated[3];
    for(int axis = 0; axis < 3; ++axis) {
        rotated[axis] = 0.0f;
        for(int j = 0; j < 3; ++j)
            rotated[axis] += (float)matrix->m[axis][j] * local[j] / 4096.0f;
    }
    for(int channel = 0; channel < 3; ++channel)
        out[channel] = live_ambient[channel];
    for(int i = 0; i < 3; ++i) {
        float diffuse = 0.0f;
        for(int axis = 0; axis < 3; ++axis)
            diffuse -= rotated[axis] * lights->direction[i][axis];
        if(diffuse > 0.0f)
            for(int channel = 0; channel < 3; ++channel)
                out[channel] += diffuse * lights->color[i][channel];
    }
    for(int channel = 0; channel < 3; ++channel)
        if(out[channel] > 1.0f) out[channel] = 1.0f;
}

static uint32_t live_light_argb(const float color[3]) {
    uint32_t channels[3];
    for(int i = 0; i < 3; ++i) {
        float value = color[i];
        if(value < 0.0f) value = 0.0f;
        if(value > 1.0f) value = 1.0f;
        channels[i] = (uint32_t)(value * 255.0f);
    }
    return 0xff000000 | (channels[0] << 16) |
           (channels[1] << 8) | channels[2];
}

static void live_world_to_view(const live_camera_t *camera,
                               const float world[3], float view[3]) {
    float relative[3] = {
        world[0] - camera->from[0],
        camera->from[1] - world[1],
        world[2] - camera->from[2]
    };
    for(int axis = 0; axis < 3; ++axis) {
        view[axis] = 0.0f;
        for(int j = 0; j < 3; ++j)
            view[axis] += camera->pc_rotation[axis][j] * relative[j];
    }
}

/* Clip a moving model triangle instead of losing entire limbs at close cuts. */
static int live_clip_near(const live_clip_vertex_t input[3],
                          live_clip_vertex_t output[4]) {
    const float near = 65.0f;
    int count = 0;
    live_clip_vertex_t previous = input[2];
    int previous_inside = previous.depth >= near;
    for(int i = 0; i < 3; ++i) {
        live_clip_vertex_t current = input[i];
        int inside = current.depth >= near;
        if(inside != previous_inside) {
            float t = (near - previous.depth) /
                      (current.depth - previous.depth);
            live_clip_vertex_t *cut = &output[count++];
            for(int axis = 0; axis < 3; ++axis)
                cut->world[axis] = previous.world[axis] +
                                   t * (current.world[axis] -
                                        previous.world[axis]);
            cut->u = previous.u + t * (current.u - previous.u);
            cut->v = previous.v + t * (current.v - previous.v);
            cut->depth = near;
            for(int channel = 0; channel < 3; ++channel)
                cut->color[channel] = previous.color[channel] +
                    t * (current.color[channel] - previous.color[channel]);
        }
        if(inside) output[count++] = current;
        previous = current;
        previous_inside = inside;
    }
    return count;
}

static void live_draw_models(void) {
    const uint8_t *frame = live_frame(current_frame);
    const live_camera_t *camera = &live_cameras[frame[0]];
    const live_matrix_t *matrices = (const live_matrix_t *)(frame + LIVE_MATRIX_OFFSET);
    for(int actor = 0; actor < 3; ++actor) {
        if(!(frame[1] & (1u << actor))) continue;
        live_entity_lights_t lights;
        live_prepare_lights(frame + LIVE_ACTOR_OFFSET + actor * 16, &lights);
        pvr_poly_cxt_t context;
        pvr_poly_hdr_t header;
        pvr_poly_cxt_txr(&context, PVR_LIST_PT_POLY, PVR_TXRFMT_ARGB1555,
                         256, 256, textures[actor], PVR_FILTER_NEAREST);
        context.gen.culling = PVR_CULLING_NONE;
        context.gen.alpha = PVR_ALPHA_ENABLE;
        context.depth.comparison = PVR_DEPTHCMP_GREATER;
        context.depth.write = PVR_DEPTHWRITE_ENABLE;
        pvr_poly_compile(&header, &context);
        pvr_prim(&header, sizeof(header));
        /* ROOM1060's enemy slot 1 is Jill with behavior_flags=2. The PC
           loads WS212.TMD into her hand joint; it is not part of EM1021. */
        int passes = actor == 2 && live_jill_weapon.count ? 2 : 1;
        for(int pass = 0; pass < passes; ++pass) {
            const live_model_t *model = pass ? &live_jill_weapon :
                                              &live_models[actor];
            for(uint32_t t = 0; t < model->count; ++t) {
            const live_triangle_t *triangle = &model->triangles[t];
            const live_matrix_t *matrix =
                &matrices[actor * LIVE_JOINTS + triangle->bone];
            live_clip_vertex_t source[3], polygon[4];
            for(int corner = 0; corner < 3; ++corner) {
                float local[3] = {
                    (float)triangle->xyz[corner][0],
                    -(float)triangle->xyz[corner][1],
                    (float)triangle->xyz[corner][2]
                };
                float relative[3];
                for(int axis = 0; axis < 3; ++axis) {
                    int64_t rotated = 0;
                    for(int j = 0; j < 3; ++j)
                        rotated += (int32_t)matrix->m[axis][j] *
                                   (int32_t)local[j];
                    float translated = (float)matrix->t[axis] -
                                       camera->from[axis];
                    if(axis == 1) translated = -translated;
                    relative[axis] = translated + (float)rotated / 4096.0f;
                }
                for(int axis = 0; axis < 3; ++axis) {
                    float view = 0.0f;
                    for(int j = 0; j < 3; ++j)
                        view += camera->pc_rotation[axis][j] * relative[j];
                    source[corner].world[axis] = view;
                }
                source[corner].u = (triangle->page * 128.0f +
                                    triangle->uv[corner][0]) / 256.0f;
                source[corner].v = triangle->uv[corner][1] / 256.0f;
                source[corner].depth = source[corner].world[2];
                live_vertex_light(&lights, matrix,
                                  triangle->normal[corner],
                                  source[corner].color);
            }
            int count = live_clip_near(source, polygon);
            for(int part = 1; part + 1 < count; ++part) {
                int ids[3] = {0, part, part + 1};
                for(int corner = 0; corner < 3; ++corner) {
                    const live_clip_vertex_t *source_vertex = &polygon[ids[corner]];
                    float projected[3];
                    if(live_project_model(camera, source_vertex->world,
                                    projected) != 0) break;
                    pvr_vertex_t vertex;
                    vertex.flags = corner == 2 ? PVR_CMD_VERTEX_EOL :
                                                  PVR_CMD_VERTEX;
                    vertex.x = projected[0];
                    vertex.y = projected[1];
                    vertex.z = projected[2];
                    vertex.u = source_vertex->u;
                    vertex.v = source_vertex->v;
                    vertex.argb = live_light_argb(source_vertex->color);
                    vertex.oargb = 0;
                    pvr_prim(&vertex, sizeof(vertex));
                }
            }
            }
        }
    }
}

static void live_draw_shadows(void) {
    const uint8_t *frame = live_frame(current_frame);
    const live_camera_t *camera = &live_cameras[frame[0]];
    pvr_poly_cxt_t context;
    pvr_poly_hdr_t header;
    pvr_poly_cxt_txr(&context, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444,
                     32, 32, textures[3], PVR_FILTER_BILINEAR);
    context.gen.culling = PVR_CULLING_NONE;
    context.gen.alpha = PVR_ALPHA_ENABLE;
    context.blend.src = PVR_BLEND_SRCALPHA;
    context.blend.dst = PVR_BLEND_INVSRCALPHA;
    context.depth.comparison = PVR_DEPTHCMP_ALWAYS;
    context.depth.write = PVR_DEPTHWRITE_DISABLE;
    pvr_poly_compile(&header, &context);
    pvr_prim(&header, sizeof(header));
    for(int actor = 0; actor < 3; ++actor) {
        if(!(frame[1] & (1u << actor))) continue;
        const uint8_t *position = frame + LIVE_ACTOR_OFFSET + actor * 16;
        float x = (float)(int32_t)le32(position);
        float y = (float)(int32_t)le32(position + 4);
        float z = (float)(int32_t)le32(position + 8);
        float angle = (int16_t)le16(position + 12) *
                      3.14159265358979323846f / 2048.0f;
        float c = cosf(angle), s = sinf(angle);
        float half_width = actor == 0 ? 500.0f : 512.0f;
        float half_height = actor == 0 ? 700.0f : 640.0f;
        live_clip_vertex_t corners[4];
        for(int corner = 0; corner < 4; ++corner) {
            float local_x = (corner & 1) ? half_width : -half_width;
            float local_z = ((corner & 2) ? -half_height : half_height) - 80.0f;
            float world[3] = {x + c * local_x + s * local_z,
                              y,
                              z - s * local_x + c * local_z};
            live_world_to_view(camera, world, corners[corner].world);
            corners[corner].u = (corner & 1) ? 26.0f / 32.0f : 0.0f;
            corners[corner].v = (corner & 2) ? 29.0f / 32.0f : 0.0f;
            corners[corner].depth = corners[corner].world[2];
            for(int channel = 0; channel < 3; ++channel)
                corners[corner].color[channel] = 1.0f;
        }
        static const int shadow_indices[6] = {0, 1, 2, 2, 1, 3};
        for(int face = 0; face < 2; ++face) {
            live_clip_vertex_t triangle[3], polygon[4];
            for(int corner = 0; corner < 3; ++corner)
                triangle[corner] = corners[shadow_indices[face * 3 + corner]];
            int count = live_clip_near(triangle, polygon);
            for(int part = 1; part + 1 < count; ++part) {
                int ids[3] = {0, part, part + 1};
                for(int corner = 0; corner < 3; ++corner) {
                    const live_clip_vertex_t *point = &polygon[ids[corner]];
                    float projected[3];
                    if(live_project_model(camera, point->world, projected) != 0)
                        break;
                    pvr_vertex_t vertex;
                    vertex.flags = corner == 2 ? PVR_CMD_VERTEX_EOL :
                                                  PVR_CMD_VERTEX;
                    vertex.x = projected[0];
                    vertex.y = projected[1];
                    vertex.z = 1.1f;
                    vertex.u = point->u;
                    vertex.v = point->v;
                    vertex.argb = 0xffffffff;
                    vertex.oargb = 0;
                    pvr_prim(&vertex, sizeof(vertex));
                }
            }
        }
    }
}

void scene_preview_draw_shadows(void) {
    if(live_frames) live_draw_shadows();
    else scene_preview_draw_list(1);
}

void scene_preview_draw_models(void) {
    if(live_frames) live_draw_models();
    else scene_preview_draw_list(0);
}

void scene_preview_draw_overlays(int camera_id) {
    if(camera_id < 0 || camera_id >= ROOM_MASK_CAMERAS || !overlays[camera_id] ||
       !overlay_textures[camera_id]) return;
    pvr_poly_cxt_t context;
    pvr_poly_hdr_t header;
    pvr_poly_cxt_txr(&context, PVR_LIST_PT_POLY, PVR_TXRFMT_ARGB1555,
                     256, 256, overlay_textures[camera_id],
                     PVR_FILTER_NEAREST);
    context.gen.culling = PVR_CULLING_NONE;
    context.gen.alpha = PVR_ALPHA_ENABLE;
    context.depth.comparison = PVR_DEPTHCMP_GREATER;
    /* These are cutout foreground surfaces, not flat UI. Opaque texels must
       enter the same depth buffer as actors and other room masks. Otherwise a
       farther sprite submitted later can paint over a nearer one. */
    context.depth.write = PVR_DEPTHWRITE_ENABLE;
    pvr_poly_compile(&header, &context);
    /* ROOM106 takes DrawRoomSpr's backward-walk path. Keep that order for
       equal-depth pixels while the depth test resolves different distances. */
    for(int i = (int)overlay_count[camera_id] - 1; i >= 0; --i) {
        if(live_frames) {
            const uint8_t *frame = live_frame(current_frame);
            if(i >= frame[4] || !(le64(frame + 16) & ((uint64_t)1 << i)))
                continue;
        }
        const scene_overlay_t *overlay = &overlays[camera_id][i];
        /* PC AddSprite stores fade<<4 for nonzero depth; its zero-depth
           special case uses slot 550. Models use the same view-space units. */
        float z = overlay->depth ? 100000.0f / (overlay->depth * 16.0f)
                                 : 100000.0f / 550.0f;
        float x0 = 2.0f * overlay->x;
        float y0 = 2.0f * overlay->y;
        float x1 = x0 + 2.0f * overlay->width;
        float y1 = y0 + 2.0f * overlay->height;
        float u0 = overlay->u / 256.0f;
        float v0 = overlay->v / 256.0f;
        float u1 = (overlay->u + overlay->width) / 256.0f;
        float v1 = (overlay->v + overlay->height) / 256.0f;
        pvr_prim(&header, sizeof(header));
        for(int corner = 0; corner < 4; ++corner) {
            pvr_vertex_t vertex;
            vertex.flags = corner == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
            vertex.x = (corner & 1) ? x1 : x0;
            vertex.y = (corner & 2) ? y1 : y0;
            vertex.z = z;
            vertex.u = (corner & 1) ? u1 : u0;
            vertex.v = (corner & 2) ? v1 : v0;
            vertex.argb = 0xffffffff;
            vertex.oargb = 0;
            pvr_prim(&vertex, sizeof(vertex));
        }
    }
}
