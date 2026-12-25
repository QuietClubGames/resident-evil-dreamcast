#ifndef RE1DC_SCENE_PREVIEW_H
#define RE1DC_SCENE_PREVIEW_H

/* Uses PC-decomp verified event/pose replay when available, otherwise preview. */
int scene_preview_load(int selected_character);
/* Returns nonzero when a new pose (or the first pose) needs drawing. */
int scene_preview_advance(int voice_busy);
int scene_preview_current_camera(void);
void scene_preview_restart(void);
void scene_preview_report_timing(void);
int scene_preview_take_voice_cue(void);
int scene_preview_take_sfx_cue(int slot);
void scene_preview_draw_shadows(void);
void scene_preview_draw_models(void);
void scene_preview_draw_overlays(int camera_id);

#endif
