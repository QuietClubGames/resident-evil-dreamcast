// AVI container reader and Cinepak decoder for the game's movies. See
// movie_avi.h. The Cinepak bitstream handling follows the format as FFmpeg's
// decoder (libavcodec/cinepak.c) reads it, so that the two can be compared
// frame for frame; no FFmpeg code is used.
#include "movie_avi.h"

#include <stdlib.h>
#include <string.h>

namespace {

uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
uint32_t be16(const uint8_t *p) { return ((uint32_t)p[0] << 8) | p[1]; }
uint32_t be24(const uint8_t *p) {
    return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
}
uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}
bool tag(const uint8_t *p, const char *name) { return memcmp(p, name, 4) == 0; }

bool read_at(const MovieIO *io, uint32_t offset, void *out, size_t bytes) {
    return io->seek(io->user, offset) && io->read(io->user, out, bytes);
}

// The stream header list ('strl'): one 'strh' and one 'strf'.
bool parse_stream(const MovieIO *io, uint32_t start, uint32_t end,
                  MovieInfo *info) {
    uint8_t header[8];
    uint8_t strh[56] = {};
    uint8_t strf[40] = {};
    bool haveStrh = false, haveStrf = false;
    for(uint32_t at = start; at + 8 <= end;) {
        if(!read_at(io, at, header, 8)) return false;
        const uint32_t size = le32(header + 4);
        if(tag(header, "strh")) {
            const size_t take = size < sizeof(strh) ? size : sizeof(strh);
            if(!io->read(io->user, strh, take)) return false;
            haveStrh = true;
        } else if(tag(header, "strf")) {
            const size_t take = size < sizeof(strf) ? size : sizeof(strf);
            if(!io->read(io->user, strf, take)) return false;
            haveStrf = true;
        }
        at += 8 + ((size + 1) & ~1u);
    }
    if(!haveStrh || !haveStrf) return true;     // not a stream we use
    if(tag(strh, "vids") && info->width == 0) {
        info->scale = le32(strh + 20);
        info->rate = le32(strh + 24);
        info->frameCount = le32(strh + 32);
        info->width = le32(strf + 4);
        info->height = le32(strf + 8);
        info->cinepak = tag(strf + 16, "cvid") || tag(strf + 16, "CVID");
    } else if(tag(strh, "auds") && !info->hasAudio) {
        if(le16(strf) == 1) {                   // WAVE_FORMAT_PCM
            info->hasAudio = true;
            info->audioChannels = le16(strf + 2);
            info->audioRate = le32(strf + 4);
            info->audioBits = le16(strf + 14);
        }
    }
    return true;
}

bool parse_headers(const MovieIO *io, uint32_t start, uint32_t end,
                   MovieInfo *info) {
    uint8_t header[12];
    for(uint32_t at = start; at + 8 <= end;) {
        if(!read_at(io, at, header, 8)) return false;
        const uint32_t size = le32(header + 4);
        if(tag(header, "LIST")) {
            if(!io->read(io->user, header + 8, 4)) return false;
            if(tag(header + 8, "strl") &&
               !parse_stream(io, at + 12, at + 8 + size, info))
                return false;
        }
        at += 8 + ((size + 1) & ~1u);
    }
    return true;
}

} // namespace

bool movie_open(const MovieIO *io, MovieInfo *info) {
    memset(info, 0, sizeof(*info));
    uint8_t header[12];
    if(!read_at(io, 0, header, 12)) return false;
    if(!tag(header, "RIFF") || !tag(header + 8, "AVI ")) return false;
    const uint32_t riffEnd = 8 + le32(header + 4);

    for(uint32_t at = 12; at + 8 <= riffEnd;) {
        if(!read_at(io, at, header, 8)) return false;
        const uint32_t size = le32(header + 4);
        if(tag(header, "LIST")) {
            if(!io->read(io->user, header + 8, 4)) return false;
            if(tag(header + 8, "hdrl")) {
                if(!parse_headers(io, at + 12, at + 8 + size, info))
                    return false;
            } else if(tag(header + 8, "movi")) {
                info->moviBase = at + 8;        // the 'movi' tag itself
                info->moviStart = at + 12;
                info->moviEnd = at + 8 + size;
                break;
            }
        }
        at += 8 + ((size + 1) & ~1u);
    }
    if(info->moviStart == 0 || info->width == 0 || info->height == 0 ||
       info->rate == 0 || info->scale == 0)
        return false;
    return io->seek(io->user, info->moviStart);
}

MovieChunk movie_chunk_header(const MovieIO *io, const MovieInfo *info,
                              uint32_t *position, uint32_t *size) {
    for(;;) {
        if(*position + 8 > info->moviEnd) return MOVIE_CHUNK_END;
        uint8_t header[12];
        if(!read_at(io, *position, header, 8)) return MOVIE_CHUNK_ERROR;
        if(tag(header, "LIST")) {               // 'rec ' group: step inside
            *position += 12;
            continue;
        }
        *size = le32(header + 4);
        *position += 8;
        if(*position + *size > info->moviEnd) return MOVIE_CHUNK_ERROR;
        if(header[0] == '0' && header[1] == '0' &&
           header[2] == 'd' && (header[3] == 'c' || header[3] == 'b'))
            return MOVIE_CHUNK_VIDEO;
        if(header[0] == '0' && header[1] == '1' &&
           header[2] == 'w' && header[3] == 'b')
            return MOVIE_CHUNK_AUDIO;
        return MOVIE_CHUNK_OTHER;
    }
}

bool movie_read_index(const MovieIO *io, const MovieInfo *info,
                      uint32_t fileSize, MovieIndex *index) {
    memset(index, 0, sizeof(*index));
    uint8_t header[8];
    uint32_t at = info->moviEnd;
    uint32_t size = 0;
    for(;; at += 8 + ((size + 1) & ~1u)) {
        if(at + 8 > fileSize || !read_at(io, at, header, 8)) return false;
        size = le32(header + 4);
        if(tag(header, "idx1")) break;
    }
    const uint32_t entries = size / 16;
    if(entries == 0 || at + 8 + entries * 16 > fileSize) return false;
    uint8_t *raw = (uint8_t *)malloc((size_t)entries * 16);
    if(!raw || !io->read(io->user, raw, (size_t)entries * 16)) {
        free(raw);
        return false;
    }
    // idx1 offsets are relative to the 'movi' tag in most files and absolute
    // in some. The first stream entry settles it: it must land on a chunk
    // whose header carries the same id. ('rec ' group entries point at a LIST
    // header, so they cannot be used for this.)
    uint32_t base = info->moviBase;
    uint32_t frameEntries = 0, soundEntries = 0;
    bool probed = false;
    for(uint32_t i = 0; i < entries; ++i) {
        const uint8_t *entry = raw + (size_t)i * 16;
        if(entry[0] != '0') continue;
        if(!probed) {
            uint8_t probe[4];
            if(!(read_at(io, base + le32(entry + 8), probe, 4) &&
                 memcmp(probe, entry, 4) == 0))
                base = 0;
            probed = true;
        }
        if(entry[1] == '0' && entry[2] == 'd') ++frameEntries;
        else if(entry[1] == '1' && entry[2] == 'w') ++soundEntries;
    }
    index->frames = (MovieFrameIndex *)malloc((size_t)(frameEntries + 1) * sizeof(MovieFrameIndex));
    index->sound = (MovieSoundIndex *)malloc((size_t)(soundEntries + 1) * sizeof(MovieSoundIndex));
    if(!index->frames || !index->sound) {
        free(raw);
        movie_free_index(index);
        return false;
    }
    uint32_t soundBytes = 0;
    for(uint32_t i = 0; i < entries; ++i) {
        const uint8_t *entry = raw + (size_t)i * 16;
        if(entry[0] != '0') continue;
        if(entry[1] == '0' && entry[2] == 'd') {
            index->frames[index->frameCount].offset = base + le32(entry + 8);
            index->frames[index->frameCount].keyframe = (le32(entry + 4) & 0x10) ? 1 : 0;
            ++index->frameCount;
        } else if(entry[1] == '1' && entry[2] == 'w') {
            index->sound[index->soundCount].offset = base + le32(entry + 8);
            index->sound[index->soundCount].startByte = soundBytes;
            ++index->soundCount;
            soundBytes += le32(entry + 12);
        }
    }
    free(raw);
    return index->frameCount > 0;
}

void movie_free_index(MovieIndex *index) {
    free(index->frames);
    free(index->sound);
    memset(index, 0, sizeof(*index));
}

// ---------------------------------------------------------------------------
// Reading a part of the movie
// ---------------------------------------------------------------------------
namespace {

uint32_t sound_frame_bytes(const MovieInfo *info) {
    return (uint32_t)info->audioChannels * (info->audioBits / 8);
}

// Sound stream position, in bytes, of the start of video frame `frame`.
uint64_t sound_byte_at(const MovieInfo *info, int frame) {
    const uint64_t samples = (uint64_t)frame * info->scale * info->audioRate / info->rate;
    return samples * sound_frame_bytes(info);
}

} // namespace

void movie_reader_init(MovieReader *reader, const MovieIO *io,
                       const MovieInfo *info, uint32_t fileSize) {
    memset(reader, 0, sizeof(*reader));
    reader->io = io;
    reader->info = *info;
    reader->fileSize = fileSize;
    reader->ended = true;
}

void movie_reader_free(MovieReader *reader) {
    movie_free_index(&reader->index);
    reader->indexLoaded = false;
    reader->ended = true;
}

bool movie_reader_load_index(MovieReader *reader) {
    if(reader->indexLoaded) return true;
    if(!movie_read_index(reader->io, &reader->info, reader->fileSize, &reader->index))
        return false;
    reader->indexLoaded = true;
    return true;
}

bool movie_reader_start(MovieReader *reader, int firstFrame, int lastFrame) {
    const MovieInfo *info = &reader->info;
    reader->firstFrame = firstFrame;
    reader->lastFrame = lastFrame;
    reader->decodeFrom = 0;
    reader->chunkPosition = info->moviStart;
    reader->fileFrame = 0;
    reader->soundByte = 0;
    reader->soundFrom = info->hasAudio ? sound_byte_at(info, firstFrame) : 0;
    reader->soundTo = (info->hasAudio && lastFrame >= 0)
                    ? sound_byte_at(info, lastFrame + 1) : 0;
    reader->videoDone = false;
    reader->ended = false;
    if(firstFrame <= 0) return true;

    // A part from mid-file: find where its sound and its keyframe are.
    if(!movie_reader_load_index(reader)) return false;
    const MovieIndex *index = &reader->index;
    if((uint32_t)firstFrame >= index->frameCount) return false;
    int keyframe = firstFrame;
    while(keyframe > 0 && !index->frames[keyframe].keyframe) --keyframe;
    reader->decodeFrom = keyframe;

    uint32_t start = index->frames[keyframe].offset;
    if(info->hasAudio && index->soundCount > 0) {
        // The last sound chunk that begins at or before the part's first byte.
        uint32_t soundChunk = 0;
        while(soundChunk + 1 < index->soundCount &&
              index->sound[soundChunk + 1].startByte <= reader->soundFrom)
            ++soundChunk;
        if(index->sound[soundChunk].offset < start)
            start = index->sound[soundChunk].offset;
    }
    reader->chunkPosition = start;
    // What the reader will meet first from that position.
    uint32_t frame = 0;
    while(frame < index->frameCount && index->frames[frame].offset < start) ++frame;
    reader->fileFrame = (int)frame;
    uint32_t sound = 0;
    while(sound < index->soundCount && index->sound[sound].offset < start) ++sound;
    reader->soundByte = sound < index->soundCount
                      ? index->sound[sound].startByte : reader->soundFrom;
    return true;
}

MovieRead movie_reader_next(MovieReader *reader, uint32_t *position,
                            uint32_t *size, int *frame) {
    const MovieInfo *info = &reader->info;
    while(!reader->ended) {
        const bool soundDone = !info->hasAudio ||
            (reader->soundTo != 0 && reader->soundByte >= reader->soundTo);
        if(reader->videoDone && soundDone) break;

        uint32_t at = reader->chunkPosition, length = 0;
        const MovieChunk kind = movie_chunk_header(reader->io, info, &at, &length);
        if(kind == MOVIE_CHUNK_ERROR) { reader->ended = true; return MOVIE_READ_ERROR; }
        if(kind == MOVIE_CHUNK_END) break;
        reader->chunkPosition = at + ((length + 1) & ~1u);

        if(kind == MOVIE_CHUNK_VIDEO) {
            const int index = reader->fileFrame++;
            if(reader->lastFrame >= 0 && index >= reader->lastFrame)
                reader->videoDone = true;
            if(index < reader->decodeFrom) continue;
            if(reader->lastFrame >= 0 && index > reader->lastFrame) continue;
            *position = at;
            *size = length;
            *frame = index;
            return MOVIE_READ_VIDEO;
        }
        if(kind == MOVIE_CHUNK_AUDIO) {
            const uint64_t begin = reader->soundByte;
            const uint64_t end = begin + length;
            reader->soundByte = end;
            uint64_t from = begin > reader->soundFrom ? begin : reader->soundFrom;
            uint64_t to = (reader->soundTo != 0 && reader->soundTo < end) ? reader->soundTo : end;
            if(!info->hasAudio || from >= to) continue;
            *position = at + (uint32_t)(from - begin);
            *size = (uint32_t)(to - from);
            *frame = -1;
            return MOVIE_READ_SOUND;
        }
    }
    reader->ended = true;
    return MOVIE_READ_END;
}

// ---------------------------------------------------------------------------
// Cinepak
// ---------------------------------------------------------------------------
namespace {

uint8_t clip(int value) { return value < 0 ? 0 : value > 255 ? 255 : (uint8_t)value; }

MovieTexel pack565(int r, int g, int b) {
#ifdef MOVIE_TEXEL_RGB888
    return ((uint32_t)clip(r) << 16) | ((uint32_t)clip(g) << 8) | clip(b);
#else
    return (uint16_t)(((clip(r) >> 3) << 11) | ((clip(g) >> 2) << 5) | (clip(b) >> 3));
#endif
}

// Chunk ids 0x20-0x27. Bit 0: only the entries flagged in the 32-bit masks
// are present. Bit 2: greyscale, four bytes an entry instead of six.
void decode_codebook(MovieTexel codebook[256][4], int chunkId,
                     const uint8_t *data, const uint8_t *end) {
    const int entryBytes = (chunkId & 0x04) ? 4 : 6;
    uint32_t flag = 0, mask = 0;
    for(int i = 0; i < 256; ++i) {
        if((chunkId & 0x01) && !(mask >>= 1)) {
            if(data + 4 > end) break;
            flag = be32(data);
            data += 4;
            mask = 0x80000000u;
        }
        if(!(chunkId & 0x01) || (flag & mask)) {
            if(data + entryBytes > end) break;
            int u = 0, v = 0;
            if(entryBytes == 6) {
                u = (int8_t)data[4];
                v = (int8_t)data[5];
            }
            for(int k = 0; k < 4; ++k) {
                const int y = data[k];
                codebook[i][k] = pack565(y + v * 2, y - (u / 2) - v, y + u * 2);
            }
            data += entryBytes;
        }
    }
}

// Chunk ids 0x30-0x32: one 4x4 block at a time across the strip. Bit 0: a
// flag bit says whether the block is coded at all (inter frames). Bit 1: every
// block is a V1 block; otherwise another flag bit picks V1 or V4.
bool decode_vectors(CinepakDecoder *decoder, const CinepakStrip *strip,
                    uint32_t x1, uint32_t y1, uint32_t x2, uint32_t y2,
                    int chunkId, const uint8_t *data, const uint8_t *end) {
    uint32_t flag = 0, mask = 0;
    const uint32_t stride = decoder->width;
    for(uint32_t y = y1; y < y2; y += 4) {
        MovieTexel *row0 = decoder->frame + (size_t)y * stride + x1;
        MovieTexel *row1 = row0 + stride;
        MovieTexel *row2 = row1 + stride;
        MovieTexel *row3 = row2 + stride;
        for(uint32_t x = x1; x < x2; x += 4, row0 += 4, row1 += 4, row2 += 4, row3 += 4) {
            if((chunkId & 0x01) && !(mask >>= 1)) {
                if(data + 4 > end) return false;
                flag = be32(data);
                data += 4;
                mask = 0x80000000u;
            }
            if(!(chunkId & 0x01) || (flag & mask)) {
                if(!(chunkId & 0x02) && !(mask >>= 1)) {
                    if(data + 4 > end) return false;
                    flag = be32(data);
                    data += 4;
                    mask = 0x80000000u;
                }
                if((chunkId & 0x02) || (~flag & mask)) {
                    if(data >= end) return false;
                    const MovieTexel *c = strip->v1[*data++];
                    row0[0] = row0[1] = row1[0] = row1[1] = c[0];
                    row0[2] = row0[3] = row1[2] = row1[3] = c[1];
                    row2[0] = row2[1] = row3[0] = row3[1] = c[2];
                    row2[2] = row2[3] = row3[2] = row3[3] = c[3];
                } else if(flag & mask) {
                    if(data + 4 > end) return false;
                    const MovieTexel *a = strip->v4[data[0]];
                    const MovieTexel *b = strip->v4[data[1]];
                    const MovieTexel *c = strip->v4[data[2]];
                    const MovieTexel *d = strip->v4[data[3]];
                    data += 4;
                    row0[0] = a[0]; row0[1] = a[1]; row0[2] = b[0]; row0[3] = b[1];
                    row1[0] = a[2]; row1[1] = a[3]; row1[2] = b[2]; row1[3] = b[3];
                    row2[0] = c[0]; row2[1] = c[1]; row2[2] = d[0]; row2[3] = d[1];
                    row3[0] = c[2]; row3[1] = c[3]; row3[2] = d[2]; row3[3] = d[3];
                }
            }
        }
    }
    return true;
}

bool decode_strip(CinepakDecoder *decoder, CinepakStrip *strip,
                  uint32_t x1, uint32_t y1, uint32_t x2, uint32_t y2,
                  const uint8_t *data, const uint8_t *end) {
    if(x2 > decoder->width || y2 > decoder->height || x1 >= x2 || y1 >= y2)
        return false;
    while(data + 4 <= end) {
        const int chunkId = data[0];
        const uint32_t declared = be24(data + 1);
        if(declared < 4) return false;
        data += 4;
        const uint8_t *chunkEnd = data + (declared - 4);
        if(chunkEnd > end) chunkEnd = end;
        switch(chunkId) {
        case 0x20: case 0x21: case 0x24: case 0x25:
            decode_codebook(strip->v4, chunkId, data, chunkEnd);
            break;
        case 0x22: case 0x23: case 0x26: case 0x27:
            decode_codebook(strip->v1, chunkId, data, chunkEnd);
            break;
        case 0x30: case 0x31: case 0x32:
            return decode_vectors(decoder, strip, x1, y1, x2, y2, chunkId,
                                  data, chunkEnd);
        default:
            break;
        }
        data = chunkEnd;
    }
    return false;
}

} // namespace

bool cinepak_init(CinepakDecoder *decoder, uint32_t width, uint32_t height,
                  MovieTexel *frame) {
    memset(decoder, 0, sizeof(*decoder));
    if(width == 0 || height == 0 || (width & 3) || (height & 3) || !frame)
        return false;
    decoder->strips = (CinepakStrip *)calloc(CINEPAK_MAX_STRIPS, sizeof(CinepakStrip));
    if(!decoder->strips) return false;
    decoder->width = width;
    decoder->height = height;
    decoder->frame = frame;
    return true;
}

void cinepak_free(CinepakDecoder *decoder) {
    free(decoder->strips);
    memset(decoder, 0, sizeof(*decoder));
}

bool cinepak_decode(CinepakDecoder *decoder, const uint8_t *data, size_t size) {
    if(!decoder->strips || size < 10) return false;
    const uint8_t *end = data + size;
    const int frameFlags = data[0];
    uint32_t stripCount = be16(data + 8);
    if(stripCount > CINEPAK_MAX_STRIPS) stripCount = CINEPAK_MAX_STRIPS;
    data += 10;

    uint32_t y0 = 0;
    for(uint32_t i = 0; i < stripCount; ++i) {
        if(data + 12 > end) return false;
        // A zero top means "directly under the previous strip", and the
        // bottom field is then the strip's height.
        uint32_t y1 = be16(data + 4);
        uint32_t y2 = be16(data + 8);
        if(y1 == 0) { y1 = y0; y2 = y0 + y2; }
        const uint32_t x1 = be16(data + 6);
        const uint32_t x2 = be16(data + 10);
        const uint32_t declared = be24(data + 1);
        if(declared < 12) return false;
        data += 12;
        const uint8_t *stripEnd = data + (declared - 12);
        if(stripEnd > end) stripEnd = end;
        // Unless the frame says otherwise, a strip starts from the codebooks
        // the strip above it ended with.
        if(i > 0 && !(frameFlags & 0x01))
            memcpy(&decoder->strips[i], &decoder->strips[i - 1], sizeof(CinepakStrip));
        if(!decode_strip(decoder, &decoder->strips[i], x1, y1, x2, y2, data, stripEnd))
            return false;
        data = stripEnd;
        y0 = y2;
    }
    return true;
}
