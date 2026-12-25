#ifndef RE1DC_MOVIE_PLAYER_H
#define RE1DC_MOVIE_PLAYER_H

#include <stdint.h>

/* Plays one prepared PVR-native YUV video with 16-bit mono PCM audio. After the grace
   period, a newly pressed button in cancel_buttons stops both streams. */
int movie_player_play(const char *video_path, const char *pcm_path,
                      uint32_t sample_rate, double frame_rate,
                      double cancel_delay_seconds,
                      uint32_t cancel_buttons);

#endif
