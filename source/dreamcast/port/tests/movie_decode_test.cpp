// Host test for movie_avi.cpp, run over the game's own movie files.
//
// 1. Every video frame is decoded and compared, texel for texel, with FFmpeg's
//    Cinepak decoder (run as a child process).
// 2. The idx1 index is checked against the chunks actually in the file.
// 3. The part reader is checked: read whole, and read the way the prologue is
//    played for Jill - a first part that stops early and a second that starts
//    in mid-file. Each part must deliver exactly its frames, exactly its
//    stretch of the soundtrack, and - decoding from the keyframe before it -
//    exactly the picture a straight decode shows at that frame.
//
// Build and run natively:
//
//   g++ -std=gnu++17 -O2 -o /tmp/movie_decode_test
//       dreamcast/port/tests/movie_decode_test.cpp dreamcast/port/movie_avi.cpp
//   /tmp/movie_decode_test "/path/to/USA/Movie"/*.avi
#include "../movie_avi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

static bool file_read(void *user, void *destination, size_t bytes) {
    return fread(destination, 1, bytes, (FILE *)user) == bytes;
}
static bool file_seek(void *user, uint32_t offset) {
    return fseek((FILE *)user, (long)offset, SEEK_SET) == 0;
}

struct PartResult {
    bool ok = true;
    int firstVideo = -1;
    int lastVideo = -1;
    int videoCount = 0;
    bool contiguous = true;
    std::vector<uint8_t> sound;
};

// Read one part through the reader, decoding its video into `decoder` and
// keeping a copy of the picture at frame `keep` in *kept.
static PartResult read_part(MovieReader *reader, MovieIO *io, int first, int last,
                            CinepakDecoder *decoder, int keep, std::vector<uint16_t> *kept) {
    PartResult result;
    if(!movie_reader_start(reader, first, last)) { result.ok = false; return result; }
    std::vector<uint8_t> chunk;
    for(;;) {
        uint32_t position = 0, size = 0;
        int frame = -1;
        const MovieRead kind = movie_reader_next(reader, &position, &size, &frame);
        if(kind == MOVIE_READ_END) break;
        if(kind == MOVIE_READ_ERROR) { result.ok = false; break; }
        chunk.resize(size);
        if(size && (!io->seek(io->user, position) || !io->read(io->user, chunk.data(), size))) {
            result.ok = false;
            break;
        }
        if(kind == MOVIE_READ_SOUND) {
            result.sound.insert(result.sound.end(), chunk.begin(), chunk.end());
        } else {
            if(result.firstVideo < 0) result.firstVideo = frame;
            else if(frame != result.lastVideo + 1) result.contiguous = false;
            result.lastVideo = frame;
            ++result.videoCount;
            if(size && !cinepak_decode(decoder, chunk.data(), size)) result.ok = false;
            if(frame == keep && kept)
                kept->assign(decoder->frame, decoder->frame + (size_t)decoder->width * decoder->height);
        }
    }
    return result;
}

static int test_file(const char *path) {
    FILE *file = fopen(path, "rb");
    if(!file) { printf("%s: cannot open\n", path); return 1; }
    fseek(file, 0, SEEK_END);
    const uint32_t fileSize = (uint32_t)ftell(file);
    MovieIO io = { file, file_read, file_seek };
    MovieInfo info;
    if(!movie_open(&io, &info) || !info.cinepak) {
        printf("%s: not a Cinepak AVI this reader accepts\n", path);
        fclose(file);
        return 1;
    }

    std::string command = "ffmpeg -v error -i \"" + std::string(path) +
                          "\" -an -fps_mode passthrough -f rawvideo -pix_fmt rgb24 -";
    FILE *reference = popen(command.c_str(), "r");
    if(!reference) { printf("%s: cannot run ffmpeg\n", path); fclose(file); return 1; }

    const size_t texels = (size_t)info.width * info.height;
    std::vector<uint16_t> frame(texels, 0);
    std::vector<uint8_t> rgb(texels * 3);
    std::vector<uint8_t> chunk;
    std::vector<uint8_t> soundtrack;
    CinepakDecoder decoder;
    if(!cinepak_init(&decoder, info.width, info.height, frame.data())) return 1;

    // --- 1. straight decode against the reference ---------------------------
    const int frameTotal = (int)info.frameCount;
    const int cut = frameTotal >= 120 ? (frameTotal * 2) / 3 : -1;     // last frame of part one
    int resume = cut >= 0 ? cut + 107 : -1;                            // first frame of part two
    if(resume >= frameTotal - 2) resume = cut + (frameTotal - cut) / 2;
    if(strstr(path, "pu.avi") || strstr(path, "PU.avi")) { /* the game's own cut */ }
    std::vector<uint16_t> straightAtResume;

    uint32_t position = info.moviStart, size = 0;
    uint32_t frames = 0, empty = 0, mismatched = 0, failed = 0;
    uint64_t wrongTexels = 0;
    std::vector<uint32_t> videoOffsets;
    for(;;) {
        const uint32_t header = position;
        const MovieChunk kind = movie_chunk_header(&io, &info, &position, &size);
        if(kind == MOVIE_CHUNK_END) break;
        if(kind == MOVIE_CHUNK_ERROR) { printf("%s: bad chunk at %u\n", path, header); ++failed; break; }
        chunk.resize(size);
        if(size && (!io.seek(io.user, position) || !io.read(io.user, chunk.data(), size))) { ++failed; break; }
        if(kind == MOVIE_CHUNK_AUDIO) soundtrack.insert(soundtrack.end(), chunk.begin(), chunk.end());
        if(kind == MOVIE_CHUNK_VIDEO) {
            videoOffsets.push_back(position - 8);
            if(size == 0) {
                ++empty;                    // a dropped frame: the picture repeats
            } else if(!cinepak_decode(&decoder, chunk.data(), size)) {
                ++failed;
            } else if(fread(rgb.data(), 1, rgb.size(), reference) != rgb.size()) {
                printf("%s: the reference ran out at frame %u\n", path, frames);
                ++failed;
            } else {
                uint64_t wrong = 0;
                for(size_t i = 0; i < texels; ++i) {
                    const uint16_t expected = (uint16_t)(((rgb[i * 3] >> 3) << 11) |
                        ((rgb[i * 3 + 1] >> 2) << 5) | (rgb[i * 3 + 2] >> 3));
                    if(frame[i] != expected) ++wrong;
                }
                if(wrong) { ++mismatched; wrongTexels += wrong; }
            }
            if((int)frames == resume) straightAtResume = frame;
            ++frames;
        }
        position += (size + 1) & ~1u;
    }
    const bool referenceDone = fread(rgb.data(), 1, 1, reference) == 0;
    pclose(reference);

    // --- 2. the index -------------------------------------------------------
    MovieIndex index;
    uint32_t keyframes = 0, indexWrong = 0;
    const bool haveIndex = movie_read_index(&io, &info, fileSize, &index);
    for(uint32_t i = 0; haveIndex && i < index.frameCount; ++i) {
        keyframes += index.frames[i].keyframe;
        if(i >= videoOffsets.size() || index.frames[i].offset != videoOffsets[i]) ++indexWrong;
    }
    const uint32_t indexed = haveIndex ? index.frameCount : 0;
    movie_free_index(&index);

    // --- 3. the part reader -------------------------------------------------
    const uint32_t soundFrame = info.hasAudio ? info.audioChannels * (info.audioBits / 8) : 1;
    auto soundAt = [&](int f) -> size_t {
        const uint64_t samples = (uint64_t)f * info.scale * info.audioRate / info.rate;
        const uint64_t bytes = samples * soundFrame;
        return bytes > soundtrack.size() ? soundtrack.size() : (size_t)bytes;
    };
    auto sameSound = [&](const PartResult &part, size_t from, size_t to) {
        return part.sound.size() == to - from &&
               (to == from || memcmp(part.sound.data(), soundtrack.data() + from, to - from) == 0);
    };
    MovieReader reader;
    movie_reader_init(&reader, &io, &info, fileSize);
    int partFailures = 0;
    {
        std::fill(frame.begin(), frame.end(), 0);
        const PartResult whole = read_part(&reader, &io, 0, -1, &decoder, -1, nullptr);
        if(!whole.ok || !whole.contiguous || whole.firstVideo != 0 ||
           whole.lastVideo != frameTotal - 1 || !sameSound(whole, 0, soundtrack.size())) {
            printf("  whole-file read wrong: video %d..%d (%d), sound %zu of %zu\n",
                   whole.firstVideo, whole.lastVideo, whole.videoCount,
                   whole.sound.size(), soundtrack.size());
            ++partFailures;
        }
    }
    int keyframeUsed = -1;
    if(cut >= 0) {
        std::fill(frame.begin(), frame.end(), 0);
        const PartResult one = read_part(&reader, &io, 0, cut, &decoder, -1, nullptr);
        if(!one.ok || !one.contiguous || one.firstVideo != 0 || one.lastVideo != cut ||
           !sameSound(one, 0, soundAt(cut + 1))) {
            printf("  part one wrong: video %d..%d, sound %zu, expected %zu\n",
                   one.firstVideo, one.lastVideo, one.sound.size(), soundAt(cut + 1));
            ++partFailures;
        }
        // Part two carries on in the same decoder, as the player does.
        std::vector<uint16_t> partAtResume;
        const PartResult two = read_part(&reader, &io, resume, -1, &decoder, resume, &partAtResume);
        keyframeUsed = two.firstVideo;
        if(!two.ok || !two.contiguous || two.firstVideo > resume || two.firstVideo < 0 ||
           two.lastVideo != frameTotal - 1 ||
           !sameSound(two, soundAt(resume), soundtrack.size())) {
            printf("  part two wrong: video %d..%d, sound %zu, expected %zu\n",
                   two.firstVideo, two.lastVideo, two.sound.size(),
                   soundtrack.size() - soundAt(resume));
            ++partFailures;
        }
        if(partAtResume != straightAtResume) {
            printf("  part two's picture at frame %d differs from a straight decode\n", resume);
            ++partFailures;
        }
    }
    movie_reader_free(&reader);
    cinepak_free(&decoder);
    fclose(file);

    const bool ok = failed == 0 && mismatched == 0 && referenceDone &&
                    (int)frames == frameTotal && indexed == frames && indexWrong == 0 &&
                    partFailures == 0;
    const char *name = strrchr(path, '/');
    printf("%-11s frames %u (%u empty)  mismatched %u (%llu texels)  decode failures %u  "
           "index %u entries, %u keyframes, %u wrong  sound %zu bytes  parts 0..%d and %d..end "
           "(from keyframe %d) failures %d  %s\n",
           name ? name + 1 : path, frames, empty, mismatched, (unsigned long long)wrongTexels,
           failed, indexed, keyframes, indexWrong, soundtrack.size(), cut, resume, keyframeUsed,
           partFailures, ok ? "OK" : "FAIL");
    return ok ? 0 : 1;
}

int main(int argc, char **argv) {
    int failures = 0;
    for(int i = 1; i < argc; ++i) failures += test_file(argv[i]);
    printf("%d of %d files failed\n", failures, argc - 1);
    return failures ? 1 : 0;
}
