// moviestill: the Extras menu's film stills without FFmpeg.
//
//   moviestill FILE.avi               prints: frames rate scale soundBytes soundBytesPerSecond
//   moviestill FILE.avi FRAME OUT.ppm writes video frame FRAME (from 0) as a PPM
//
// It runs the game's own AVI/Cinepak reader (dreamcast/port/movie_avi.cpp,
// checked texel for texel against FFmpeg's decoder) built for full colour
// (MOVIE_TEXEL_RGB888), so a frame comes out as FFmpeg's rgb24 would.
// make_extras_assets.py uses it when there is no ffmpeg (the Disc Builder).
//
// Build (Windows, the clang/mingw toolchain):
//   g++ -O2 -static -DMOVIE_TEXEL_RGB888 -o moviestill.exe
//       installer/moviestill/moviestill.cpp dreamcast/port/movie_avi.cpp
#include "../../dreamcast/port/movie_avi.h"

#include <stdio.h>
#include <stdlib.h>
#include <vector>

static bool file_read(void *user, void *destination, size_t bytes) {
    return fread(destination, 1, bytes, (FILE *)user) == bytes;
}
static bool file_seek(void *user, uint32_t offset) {
    return fseek((FILE *)user, (long)offset, SEEK_SET) == 0;
}

int main(int argc, char **argv) {
    if(argc != 2 && argc != 4) {
        fprintf(stderr, "usage: moviestill FILE.avi [FRAME OUT.ppm]\n");
        return 2;
    }
    FILE *file = fopen(argv[1], "rb");
    if(!file) { fprintf(stderr, "cannot open %s\n", argv[1]); return 1; }
    MovieIO io = { file, file_read, file_seek };
    MovieInfo info;
    if(!movie_open(&io, &info) || !info.cinepak) { fprintf(stderr, "not a Cinepak AVI: %s\n", argv[1]); return 1; }

    const long want = argc == 4 ? atol(argv[2]) : -1;
    std::vector<MovieTexel> frame((size_t)info.width * info.height, 0);
    CinepakDecoder decoder;
    if(want >= 0 && !cinepak_init(&decoder, info.width, info.height, frame.data())) return 1;

    uint32_t position = info.moviStart, size = 0;
    uint64_t soundBytes = 0;
    long video = 0;
    std::vector<uint8_t> chunk;
    for(;;) {
        uint32_t at = position;
        const MovieChunk kind = movie_chunk_header(&io, &info, &at, &size);
        if(kind == MOVIE_CHUNK_END || kind == MOVIE_CHUNK_ERROR) break;
        if(kind == MOVIE_CHUNK_AUDIO) soundBytes += size;
        if(kind == MOVIE_CHUNK_VIDEO && want >= 0) {
            chunk.resize(size);
            if(size && (!io.seek(io.user, at) || !io.read(io.user, chunk.data(), size))) break;
            if(size) cinepak_decode(&decoder, chunk.data(), size);
            if(video == want) {
                FILE *out = fopen(argv[3], "wb");
                if(!out) return 1;
                fprintf(out, "P6\n%u %u\n255\n", info.width, info.height);
                for(MovieTexel t : frame) {
                    const uint8_t rgb[3] = { (uint8_t)(t >> 16), (uint8_t)(t >> 8), (uint8_t)t };
                    fwrite(rgb, 1, 3, out);
                }
                fclose(out);
                return 0;
            }
        }
        if(kind == MOVIE_CHUNK_VIDEO) ++video;
        position = at + ((size + 1) & ~1u);
    }
    if(want >= 0) { fprintf(stderr, "%s has no frame %ld\n", argv[1], want); return 1; }
    printf("%u %u %u %llu %u\n", info.frameCount, info.rate, info.scale, (unsigned long long)soundBytes,
           info.hasAudio ? info.audioRate * info.audioChannels * (info.audioBits / 8) : 0);
    return 0;
}
