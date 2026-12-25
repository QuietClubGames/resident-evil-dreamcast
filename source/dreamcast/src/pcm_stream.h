#ifndef RE1DC_PCM_STREAM_H
#define RE1DC_PCM_STREAM_H

#include <stdint.h>

typedef struct pcm_stream pcm_stream_t;

pcm_stream_t *pcm_stream_create(const char *path, uint32_t sample_rate);
int pcm_stream_start(pcm_stream_t *stream);
void pcm_stream_poll(pcm_stream_t *stream);
void pcm_stream_destroy(pcm_stream_t *stream);

#endif
