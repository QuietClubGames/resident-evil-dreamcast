// Reader for the game's own movie files: AVI containers holding Cinepak video
// (320x240, 10 or 15 frames a second) and PCM audio. Portable C++ with no
// platform calls, so the same code runs on the console and in the host test
// that compares every decoded frame with a reference decoder
// (dreamcast/port/tests/movie_decode_test.cpp).
#pragma once

#include <stddef.h>
#include <stdint.h>

// File access is supplied by the caller. Both return false on failure.
struct MovieIO {
    void *user;
    bool (*read)(void *user, void *destination, size_t bytes);
    bool (*seek)(void *user, uint32_t absoluteOffset);
};

struct MovieInfo {
    uint32_t width;
    uint32_t height;
    uint32_t frameCount;        // video frames, from the stream header
    uint32_t rate;              // frames per second = rate / scale
    uint32_t scale;
    bool     cinepak;           // the video stream is Cinepak ('cvid')
    bool     hasAudio;
    uint32_t audioRate;
    uint16_t audioChannels;
    uint16_t audioBits;
    uint32_t moviStart;         // file offset of the first chunk in 'movi'
    uint32_t moviEnd;           // file offset just past the last one
    uint32_t moviBase;          // what idx1 offsets are relative to
};

enum MovieChunk {
    MOVIE_CHUNK_END = 0,        // past the last chunk
    MOVIE_CHUNK_VIDEO,
    MOVIE_CHUNK_AUDIO,
    MOVIE_CHUNK_OTHER,          // to be skipped
    MOVIE_CHUNK_ERROR,
};

// Parse the headers. On success the file is positioned at info->moviStart.
bool movie_open(const MovieIO *io, MovieInfo *info);

// Read the header of the chunk at *position (which must be inside 'movi').
// On return *position is the offset of the chunk's data, *size its length;
// the chunk after it starts at *position + ((*size + 1) & ~1). 'rec ' lists
// are entered transparently.
MovieChunk movie_chunk_header(const MovieIO *io, const MovieInfo *info,
                              uint32_t *position, uint32_t *size);

// The idx1 index at the end of the file: one entry per video frame and one
// per sound chunk, each list in file order.
struct MovieFrameIndex {
    uint32_t offset;            // file offset of the chunk header
    uint8_t  keyframe;
};
struct MovieSoundIndex {
    uint32_t offset;            // file offset of the chunk header
    uint32_t startByte;         // bytes of the sound stream before this chunk
};
struct MovieIndex {
    MovieFrameIndex *frames;
    uint32_t frameCount;
    MovieSoundIndex *sound;
    uint32_t soundCount;
};
// Fills *index with malloc'd arrays; false if the file has no usable index.
// Leaves the file position undefined.
bool movie_read_index(const MovieIO *io, const MovieInfo *info,
                      uint32_t fileSize, MovieIndex *index);
void movie_free_index(MovieIndex *index);

// ---------------------------------------------------------------------------
// Reading a part of the movie in file order.
//
// The files interleave sound ahead of the picture: the sound for a frame sits
// about eight chunks before it. A part that starts in mid-file therefore has
// to begin reading at its sound, not at its first frame, and to drop whatever
// it meets on the way that belongs before the part: video chunks ahead of the
// keyframe it decodes from, and sound ahead of its first frame's time. A part
// that stops early ends its sound at its last frame's time in the same way.
// ---------------------------------------------------------------------------
struct MovieReader {
    const MovieIO *io;
    MovieInfo info;
    uint32_t fileSize;
    MovieIndex index;
    bool indexLoaded;

    uint32_t chunkPosition;     // header of the next chunk to look at
    int fileFrame;              // index of the next video chunk in the file
    uint64_t soundByte;         // sound stream position of the next sound chunk
    int decodeFrom;             // first video frame handed out (a keyframe)
    int firstFrame;             // first frame of the part
    int lastFrame;              // last frame of the part, or -1 for the end
    uint64_t soundFrom;         // sound stream window of the part
    uint64_t soundTo;           // 0 = to the end
    bool videoDone;
    bool ended;
};

enum MovieRead {
    MOVIE_READ_END = 0,
    MOVIE_READ_VIDEO,           // *frame is its index; decode it
    MOVIE_READ_SOUND,           // PCM bytes of the part, already clipped
    MOVIE_READ_ERROR,
};

// `info` comes from movie_open. Nothing is read yet.
void movie_reader_init(MovieReader *reader, const MovieIO *io,
                       const MovieInfo *info, uint32_t fileSize);
void movie_reader_free(MovieReader *reader);
// Read the index now. A part that starts in mid-file needs it and reads it
// on demand; that is a seek to the end of the file and back, which a caller
// that knows a cut is coming can get out of the way before the film starts.
bool movie_reader_load_index(MovieReader *reader);
// Begin the part [firstFrame, lastFrame]; lastFrame < 0 plays to the end.
bool movie_reader_start(MovieReader *reader, int firstFrame, int lastFrame);
// The next thing to read: *position and *size locate its bytes in the file.
// Video frames before reader->firstFrame are to be decoded but not shown.
MovieRead movie_reader_next(MovieReader *reader, uint32_t *position,
                            uint32_t *size, int *frame);

// ---------------------------------------------------------------------------
// Cinepak
// ---------------------------------------------------------------------------
#define CINEPAK_MAX_STRIPS 32

// A decoded texel: RGB565 on the console. A host tool can build with
// MOVIE_TEXEL_RGB888 for 0x00RRGGBB texels instead (installer/moviestill.cpp,
// the Extras menu's film stills, which FFmpeg used to take in full colour).
#ifdef MOVIE_TEXEL_RGB888
typedef uint32_t MovieTexel;
#else
typedef uint16_t MovieTexel;
#endif

struct CinepakStrip {
    MovieTexel v4[256][4];      // four texels: the entry's 2x2 block
    MovieTexel v1[256][4];
};

struct CinepakDecoder {
    uint32_t width;
    uint32_t height;
    MovieTexel *frame;          // width * height texels, kept between frames
    CinepakStrip *strips;       // CINEPAK_MAX_STRIPS of them
};

// `frame` must hold width * height texels and stays owned by the caller.
bool cinepak_init(CinepakDecoder *decoder, uint32_t width, uint32_t height,
                  MovieTexel *frame);
void cinepak_free(CinepakDecoder *decoder);
// Decode one frame's chunk into decoder->frame. Inter frames change only
// the blocks they code, so the buffer must not be touched in between.
bool cinepak_decode(CinepakDecoder *decoder, const uint8_t *data, size_t size);
