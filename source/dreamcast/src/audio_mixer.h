#ifndef RE1DC_AUDIO_MIXER_H
#define RE1DC_AUDIO_MIXER_H

#include <stddef.h>

typedef struct audio_clip audio_clip_t;

enum {
    AUDIO_BUS_VOICE = 0,
    AUDIO_BUS_MUSIC = 1,
    AUDIO_BUS_EFFECT = 2,
    AUDIO_BUS_EFFECT_1 = 3,
    AUDIO_BUS_EFFECT_2 = 4,
    AUDIO_BUS_EFFECT_3 = 5,
    AUDIO_BUS_COUNT = 6
};

/* One persistent AICA PCM stream mixes the independently controlled buses.
   Every clip is mono signed 16-bit PCM at 22050 Hz, preloaded from disc. */
int audio_mixer_init(void);
audio_clip_t *audio_mixer_load_clip(const char *path);
void audio_mixer_free_clip(audio_clip_t *clip);
void audio_mixer_play(int bus, const audio_clip_t *clip);
void audio_mixer_stop(int bus);
/* True until the clip's last queued samples have had time to leave AICA. */
int audio_mixer_bus_busy(int bus);
void audio_mixer_report(void);
void audio_mixer_shutdown(void);

#endif
