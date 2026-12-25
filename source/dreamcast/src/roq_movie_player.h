#ifndef RE1DC_ROQ_MOVIE_PLAYER_H
#define RE1DC_ROQ_MOVIE_PLAYER_H

#include <stdint.h>

/* The asset's original frame rate is supplied by the caller. */
int roq_movie_play(const char *path, uint32_t sample_rate, double frame_rate,
                   double cancel_delay_seconds, uint32_t cancel_buttons);

#endif
