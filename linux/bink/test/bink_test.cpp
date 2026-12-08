// bink_test <game folder>: plays the start of every movie in Assets/Bink the way the game does and checks the
// picture, the pacing and the sound; then decodes each to its end. Writes /tmp/bink_test_<movie>.ppm.
// Run with SDL_AUDIODRIVER=dummy where there is no sound card.
#include "../bink_internal.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <string>
#include <strings.h>
#include <unistd.h>
#include <vector>

// The game's own (linux/winshim) also finds files whatever their letter case; the test uses the names on disk.
extern "C" const char* PiratesUnixPath(const char* windowsPath) {
    static std::string path;
    path = windowsPath;
    std::replace(path.begin(), path.end(), '\\', '/');
    return path.c_str();
}

static int s_failures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        printf("  FAILED: %s\n", what);
        s_failures++;
    }
}

static const int kPadding = 16;       // bytes after each row that a copy must leave alone
static const U32 kPacedFrames = 60;

// Largest difference between two pixels' green: 0 for a uniform picture.
static int Contrast(const std::vector<uint8_t>& pixels, const BINK* bink, int pitch) {
    int low = 255, high = 0;
    for (U32 y = 0; y < bink->Height; y++) {
        for (U32 x = 0; x < bink->Width; x++) {
            int green = pixels[(size_t)y * pitch + x * 4 + 1];
            low = std::min(low, green);
            high = std::max(high, green);
        }
    }
    return high - low;
}

static void WritePpm(const std::string& path, const std::vector<uint8_t>& pixels, const BINK* bink, int pitch) {
    FILE* file = fopen(path.c_str(), "wb");
    if (file == NULL) {
        return;
    }
    fprintf(file, "P6\n%u %u\n255\n", bink->Width, bink->Height);
    for (U32 y = 0; y < bink->Height; y++) {
        for (U32 x = 0; x < bink->Width; x++) {
            const uint8_t* pixel = &pixels[(size_t)y * pitch + x * 4];
            const uint8_t rgb[3] = {pixel[2], pixel[1], pixel[0]};
            fwrite(rgb, 1, 3, file);
        }
    }
    fclose(file);
}

static void TestMovie(const std::string& name) {
    std::string windowsPath = "Assets\\Bink\\" + name;
    HBINK bink = BinkOpen(windowsPath.c_str(), 0);
    if (bink == NULL) {
        printf("%s: BinkOpen failed: %s\n", name.c_str(), BinkGetError());
        s_failures++;
        return;
    }
    const double fps = (double)bink->FrameRate / bink->FrameRateDiv;
    printf("%s: %ux%u, %u frames, %u/%u = %.3f fps (%.1f s), %d sound track(s)\n", name.c_str(), bink->Width,
           bink->Height, bink->Frames, bink->FrameRate, bink->FrameRateDiv, fps, bink->Frames / fps, bink->NumTracks);
    Check(bink->Width == 640 && bink->Height == 480, "640x480");
    Check(bink->Frames > kPacedFrames, "frame count");
    Check(fps > 5.0 && fps < 61.0, "frame rate");
    Check(bink->FrameNum == 1, "starts on frame 1");
    BinkSetVolume(bink, 0, 32768);

    const int pitch = bink->Width * 4 + kPadding;
    std::vector<uint8_t> pixels((size_t)pitch * bink->Height, 0xab);
    std::vector<uint8_t> best;
    int bestContrast = 0;
    U32 bestFrame = 0;

    // The game's loop (BinkMovie::ShowFrame), polling faster than its 20 ms to time the frames more exactly.
    uint64_t start = 0;
    int waits = 0;
    for (;;) {
        if (BinkWait(bink) != 0) {
            waits++;
            SDL_Delay(1);
            continue;
        }
        if (bink->FrameNum == 1) {
            start = SDL_GetTicksNS();
        } else if (bink->FrameNum == kPacedFrames + 1) {
            break;
        }
        Check(BinkDoFrame(bink) == 0, "BinkDoFrame");
        Check(bink->LastFrameNum == bink->FrameNum, "LastFrameNum");
        Check(BinkCopyToBuffer(bink, pixels.data(), pitch, bink->Height, 0, 0, BINKCOPYALL | BINKSURFACE32) == 0,
              "BinkCopyToBuffer 32");
        int contrast = Contrast(pixels, bink, pitch);
        if (contrast >= bestContrast) {
            bestContrast = contrast;
            bestFrame = bink->FrameNum;
            best = pixels;
        }
        BinkNextFrame(bink);
    }
    const double took = (SDL_GetTicksNS() - start) * 1e-9;
    const double expected = kPacedFrames / fps;
    printf("  %u frames took %.3f s, expected %.3f s (%d waits)\n", kPacedFrames, took, expected, waits);
    Check(std::fabs(took - expected) < 0.05, "pacing");
    Check(waits > 0, "BinkWait waited");

    printf("  most contrast in frame %u: %d\n", bestFrame, bestContrast);
    Check(bestContrast > 64, "picture is not uniform");
    bool paddingKept = true, alphaOpaque = true;
    for (U32 y = 0; y < bink->Height; y++) {
        const uint8_t* row = &best[(size_t)y * pitch];
        for (int i = 0; i < kPadding; i++) {
            paddingKept = paddingKept && row[bink->Width * 4 + i] == 0xab;
        }
        for (U32 x = 0; x < bink->Width; x++) {
            alphaOpaque = alphaOpaque && row[x * 4 + 3] == 0xff;
        }
    }
    Check(paddingKept, "bytes past the row are untouched");
    Check(alphaOpaque, "alpha is 255");
    std::string ppm = "/tmp/bink_test_" + name.substr(0, name.size() - 4) + ".ppm";
    WritePpm(ppm, best, bink, pitch);
    printf("  wrote %s\n", ppm.c_str());

    // The other format the game asks for: luma in the even bytes, which must not be uniform either.
    std::vector<uint8_t> yuy2((size_t)bink->Width * 2 * bink->Height, 0);
    Check(BinkCopyToBuffer(bink, yuy2.data(), bink->Width * 2, bink->Height, 0, 0, BINKCOPYALL | BINKSURFACEYUY2) == 0,
          "BinkCopyToBuffer YUY2");
    int lumaLow = 255, lumaHigh = 0;
    for (size_t i = 0; i < yuy2.size(); i += 2) {
        lumaLow = std::min<int>(lumaLow, yuy2[i]);
        lumaHigh = std::max<int>(lumaHigh, yuy2[i]);
    }
    printf("  YUY2 luma %d..%d\n", lumaLow, lumaHigh);
    Check(lumaHigh - lumaLow > 32, "YUY2 picture is not uniform");
    Check(BinkCopyToBuffer(bink, pixels.data(), pitch, bink->Height, 0, 0, BINKCOPYALL | 1) != 0,
          "a format that is not handled fails");
    // Clipped to the buffer's height: 10 rows down in a buffer of the movie's height must stay inside it.
    std::vector<uint8_t> clipped((size_t)pitch * (bink->Height + 1), 0xab);
    Check(BinkCopyToBuffer(bink, clipped.data(), pitch, bink->Height, 0, 10, BINKCOPYALL | BINKSURFACE32) == 0,
          "copy at an offset");
    bool inside = true;
    for (int i = 0; i < pitch; i++) {
        inside = inside && clipped[(size_t)pitch * bink->Height + i] == 0xab;
    }
    Check(inside, "copy is clipped to the buffer's height");

    uint64_t sampleFrames = 0;
    float peak = 0.0f;
    bool hasSound = BinkTestSoundStats(bink, &sampleFrames, &peak);
    printf("  sound after the paced part: %s, %llu sample frames decoded, peak %.3f\n", hasSound ? "playing" : "none",
           (unsigned long long)sampleFrames, peak);
    Check(hasSound, "sound plays");
    Check(sampleFrames > 0 && peak > 0.01f, "sound is not silent");

    // The rest, as fast as it decodes: the last frame must be there.
    while (bink->FrameNum < bink->Frames) {
        BinkDoFrame(bink);
        BinkNextFrame(bink);
    }
    BinkDoFrame(bink);
    Check(BinkCopyToBuffer(bink, pixels.data(), pitch, bink->Height, 0, 0, BINKCOPYALL | BINKSURFACE32) == 0,
          "last frame copies");
    BinkNextFrame(bink);
    printf("  decoded to frame %u of %u, ReadError %u\n", bink->LastFrameNum, bink->Frames, bink->ReadError);
    Check(bink->FrameNum == bink->Frames && bink->LastFrameNum == bink->Frames, "ends on the last frame");
    Check(bink->ReadError == 0, "no read error");
    BinkClose(bink);
}

int main(int argc, char** argv) {
    if (argc < 2 || chdir(argv[1]) != 0) {
        printf("usage: bink_test <game folder>\n");
        return 2;
    }
    Check(BinkOpen("Assets\\Bink\\no_such_movie.bik", 0) == NULL, "a missing file does not open");
    printf("missing file: \"%s\"\n", BinkGetError());
    BinkSoundUseMiles(NULL);

    std::vector<std::string> names;
    DIR* folder = opendir("Assets/Bink");
    if (folder != NULL) {
        while (dirent* entry = readdir(folder)) {
            std::string name = entry->d_name;
            if (name.size() > 4 && strcasecmp(name.c_str() + name.size() - 4, ".bik") == 0) {
                names.push_back(name);
            }
        }
        closedir(folder);
    }
    std::sort(names.begin(), names.end());
    Check(!names.empty(), "movies found in Assets/Bink");
    for (const std::string& name : names) {
        TestMovie(name);
    }
    printf(s_failures == 0 ? "ALL PASSED\n" : "%d FAILED\n", s_failures);
    return s_failures != 0;
}
