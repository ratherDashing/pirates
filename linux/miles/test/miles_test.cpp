// miles_test <game folder> [an .mp3 file]: plays sounds of the game's own Assets through the mixer and checks what comes out.
// Most of it mixes by hand (no audio device, so the output is exact and takes no real time); the last part plays
// through an SDL device in real time. Run it with SDL_AUDIODRIVER=dummy where there is no sound card.
#include <mss.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <atomic>
#include <string>
#include <vector>

#include <SDL3/SDL.h>

#include "miles_internal.h"

static std::string s_gameFolder;
static int s_failures;
static std::atomic<int> s_ends;
static HSAMPLE s_endedSample;

// Stand-in for the game's (linux/winshim): here the test's paths already have the files' letter case.
extern "C" FILE* PiratesFopen(const char* path, const char* mode) {
    std::string unixPath = path[0] == '/' ? path : s_gameFolder + "/" + path;
    for (char& c : unixPath) {
        if (c == '\\') {
            c = '/';
        }
    }
    return fopen(unixPath.c_str(), mode);
}

#define CHECK(condition, ...) \
    do { \
        bool ok = (condition); \
        printf("%s  %s: ", ok ? "ok  " : "FAIL", #condition); \
        printf(__VA_ARGS__); \
        printf("\n"); \
        if (!ok) { \
            s_failures++; \
        } \
    } while (0)

static std::vector<unsigned char> ReadFile(const char* windowsPath) {
    std::vector<unsigned char> bytes;
    FILE* file = PiratesFopen(windowsPath, "rb");
    if (file == NULL) {
        printf("cannot open %s\n", windowsPath);
        exit(2);
    }
    fseek(file, 0, SEEK_END);
    bytes.resize(ftell(file));
    fseek(file, 0, SEEK_SET);
    fread(bytes.data(), 1, bytes.size(), file);
    fclose(file);
    return bytes;
}

struct Energy {
    double left = 0.0;
    double right = 0.0;
    int frames = 0;
    double Total() const {
        return left + right;
    }
};

// Mixes frames in blocks of the size an audio device would ask for and adds up each channel's energy.
static Energy MixFrames(int frames) {
    Energy energy;
    float block[512 * 2];
    while (frames > 0) {
        int count = frames < 512 ? frames : 512;
        MilesMixForTest(block, count);
        for (int i = 0; i < count; i++) {
            energy.left += block[i * 2] * block[i * 2];
            energy.right += block[i * 2 + 1] * block[i * 2 + 1];
        }
        energy.frames += count;
        frames -= count;
    }
    return energy;
}

// Mixes until the sample stops playing (at most maxFrames).
static Energy MixUntilDone(HSAMPLE sample, int maxFrames) {
    Energy energy;
    while (AIL_sample_status(sample) == SMP_PLAYING && energy.frames < maxFrames) {
        Energy block = MixFrames(256);
        energy.left += block.left;
        energy.right += block.right;
        energy.frames += block.frames;
    }
    return energy;
}

static void AILCALLBACK OnSampleEnd(HSAMPLE sample) {
    s_endedSample = sample;
    s_ends++;
    // The game's callback calls back into Miles from here.
    AIL_end_sample(sample);
}

static void TestSample2D(HDIGDRIVER dig, const std::vector<unsigned char>& wav, int rate) {
    printf("-- 2D sample\n");
    AILSOUNDINFO info;
    CHECK(AIL_WAV_info(wav.data(), &info) == 1, "format %d, %d Hz, %d bits, %d ch, %u frames, %u data bytes",
          info.format, info.rate, info.bits, info.channels, info.samples, info.data_len);
    CHECK(info.format == WAVE_FORMAT_PCM && info.channels == 1 && info.bits == 16, "mono 16-bit PCM");
    CHECK(info.samples == info.data_len / 2, "frames from the data size");
    int expected = (int)((double)info.samples * rate / info.rate);

    HSAMPLE sample = AIL_allocate_sample_handle(dig);
    CHECK(sample != NULL && AIL_sample_status(sample) == SMP_DONE, "allocated, SMP_DONE");
    AIL_init_sample(sample, DIG_F_MONO_16);
    CHECK(AIL_set_named_sample_file(sample, ".wav", wav.data(), (U32)wav.size(), 0) == 1, "set file");
    CHECK(AIL_sample_status(sample) == SMP_DONE, "still SMP_DONE before the start");
    CHECK(AIL_sample_playback_rate(sample) == (S32)info.rate, "rate %d", AIL_sample_playback_rate(sample));
    CHECK(AIL_sample_loop_count(sample) == 1, "loop count 1");

    s_ends = 0;
    AIL_start_sample(sample);
    AIL_register_EOS_callback(sample, OnSampleEnd);
    CHECK(AIL_sample_status(sample) == SMP_PLAYING, "SMP_PLAYING");
    S32 total = 0, current = 0;
    Energy head = MixFrames(rate / 10);
    AIL_sample_ms_position(sample, &total, &current);
    CHECK(total == (S32)((U64)info.samples * 1000 / info.rate), "total %d ms", total);
    CHECK(current >= 95 && current <= 105, "after 100 ms of mixing: %d ms", current);
    U32 bytes = AIL_sample_position(sample);
    CHECK(bytes >= info.rate / 10 * 2 - 200 && bytes <= info.rate / 10 * 2 + 200, "byte position %u", bytes);
    Energy rest = MixUntilDone(sample, expected * 2);
    int played = head.frames + rest.frames;
    CHECK(AIL_sample_status(sample) == SMP_DONE, "SMP_DONE at the end");
    CHECK(abs(played - expected) <= 256, "played %d frames, the file has %d", played, expected);
    CHECK(s_ends == 1 && s_endedSample == sample, "end callback called once (%d)", s_ends.load());
    double centred = head.Total() + rest.Total();
    CHECK(centred > 1.0, "not silent: energy %.1f", centred);
    CHECK(fabs(head.left - head.right) < 1e-6 * head.left, "centred: left %.3f right %.3f", head.left, head.right);
    CHECK(MixFrames(1024).Total() == 0.0, "silent after the end");

    printf("-- pan and volume\n");
    AIL_set_sample_volume_pan(sample, 1.0f, 0.0f);
    AIL_start_sample(sample);
    Energy panned = MixUntilDone(sample, expected * 2);
    CHECK(panned.left > 1.0 && panned.right == 0.0, "pan 0: left %.3f right %.3f", panned.left, panned.right);
    AIL_set_sample_volume_pan(sample, 0.5f, 0.5f);
    F32 volume = 0, pan = 0;
    AIL_sample_volume_pan(sample, &volume, &pan);
    CHECK(volume == 0.5f && pan == 0.5f, "volume and pan read back");
    AIL_start_sample(sample);
    Energy quiet = MixUntilDone(sample, expected * 2);
    // Miles' volume curve: amplitude volume^(10/6), so energy volume^(10/3).
    double ratio = quiet.Total() / centred;
    CHECK(fabs(ratio - pow(0.5, 10.0 / 3.0)) < 0.01, "volume 0.5: energy ratio %.4f (expected %.4f)", ratio,
          pow(0.5, 10.0 / 3.0));
    CHECK(s_ends == 3, "end callbacks so far: %d", s_ends.load());

    printf("-- loops, stop and resume, end\n");
    AIL_set_sample_volume_pan(sample, 1.0f, 0.5f);
    AIL_set_sample_loop_count(sample, 3);
    AIL_start_sample(sample);
    Energy looped = MixUntilDone(sample, expected * 5);
    CHECK(abs(looped.frames - expected * 3) <= 256, "3 loops: %d frames (one is %d)", looped.frames, expected);
    CHECK(fabs(looped.Total() / centred - 3.0) < 0.05, "3 loops: energy ratio %.3f", looped.Total() / centred);
    CHECK(AIL_sample_loop_count(sample) == 1 && s_ends == 4, "loop count ran down to 1, one end callback");

    AIL_set_sample_loop_count(sample, 0);
    AIL_start_sample(sample);
    Energy endless = MixFrames(expected * 4);
    CHECK(AIL_sample_status(sample) == SMP_PLAYING && endless.Total() > centred * 3.5,
          "loop count 0 still playing after 4 lengths");
    AIL_sample_ms_position(sample, NULL, &current);
    CHECK(current >= 0 && current <= total, "position wraps: %d of %d ms", current, total);
    AIL_stop_sample(sample);
    CHECK(AIL_sample_status(sample) == SMP_STOPPED, "SMP_STOPPED");
    S32 stoppedAt = 0;
    AIL_sample_ms_position(sample, NULL, &stoppedAt);
    CHECK(MixFrames(2048).Total() == 0.0, "silent while stopped");
    AIL_sample_ms_position(sample, NULL, &current);
    CHECK(current == stoppedAt, "position holds while stopped");
    AIL_resume_sample(sample);
    CHECK(AIL_sample_status(sample) == SMP_PLAYING && MixFrames(2048).Total() > 0.0, "resumed");
    AIL_end_sample(sample);
    CHECK(AIL_sample_status(sample) == SMP_DONE && s_ends == 5, "AIL_end_sample: SMP_DONE and the end callback");
    AIL_end_sample(sample);
    CHECK(s_ends == 5, "no second callback for a finished sample");

    printf("-- playback rate and byte position\n");
    AIL_set_sample_loop_count(sample, 1);
    AIL_set_sample_playback_rate(sample, info.rate * 2);
    AIL_start_sample(sample);
    Energy fast = MixUntilDone(sample, expected * 2);
    CHECK(abs(fast.frames - expected / 2) <= 256, "double rate: %d frames", fast.frames);
    AIL_set_sample_playback_rate(sample, info.rate);
    AIL_start_sample(sample);
    AIL_set_sample_position(sample, info.data_len / 2);
    CHECK(AIL_sample_position(sample) == (info.data_len / 2 & ~1u), "byte position set: %u",
          AIL_sample_position(sample));
    Energy half = MixUntilDone(sample, expected * 2);
    CHECK(abs(half.frames - expected / 2) <= 256, "from the middle: %d frames", half.frames);
    AIL_release_sample_handle(sample);
    CHECK(AIL_sample_status(sample) == SMP_FREE, "released");
}

static void TestPool(HDIGDRIVER dig, const char* streamPath) {
    printf("-- voice pool\n");
    HSAMPLE samples[300];
    int count = 0;
    while (count < 300 && (samples[count] = AIL_allocate_sample_handle(dig)) != NULL) {
        count++;
    }
    CHECK(count == 64, "%d sample handles", count);
    CHECK(AIL_open_stream(dig, streamPath, 0) == NULL, "no stream while every handle is taken");
    for (int i = 0; i < count; i++) {
        AIL_release_sample_handle(samples[i]);
    }
    HSTREAM streams[10];
    int opened = 0;
    while (opened < 10 && (streams[opened] = AIL_open_stream(dig, streamPath, 0)) != NULL) {
        opened++;
    }
    count = 0;
    while (count < 300 && (samples[count] = AIL_allocate_sample_handle(dig)) != NULL) {
        count++;
    }
    CHECK(opened == 10 && count == 54, "%d streams leave %d sample handles", opened, count);
    for (int i = 0; i < count; i++) {
        AIL_release_sample_handle(samples[i]);
    }
    for (int i = 0; i < opened; i++) {
        AIL_close_stream(streams[i]);
    }
    CHECK(AIL_open_stream(dig, "Assets\\Sounds\\no such file.wav", 0) == NULL, "a missing file does not open");
}

static void TestStream(HDIGDRIVER dig, const char* path, int rate) {
    printf("-- stream %s\n", path);
    HSTREAM stream = AIL_open_stream(dig, path, 0);
    CHECK(stream != NULL, "opened");
    if (stream == NULL) {
        return;
    }
    HSAMPLE sample = AIL_stream_sample_handle(stream);
    CHECK(sample != NULL && AIL_stream_status(stream) == SMP_STOPPED, "SMP_STOPPED before the start");
    S32 total = 0, current = -1;
    AIL_stream_ms_position(stream, &total, &current);
    CHECK(total > 1000 && current == 0, "length %d ms, at %d", total, current);
    int length = (int)((double)total * rate / 1000.0);
    CHECK(MixFrames(1024).Total() == 0.0, "silent before the start");

    AIL_set_stream_loop_count(stream, 0);
    CHECK(AIL_stream_loop_count(stream) == 0, "loop count 0");
    AIL_start_stream(stream);
    CHECK(AIL_stream_status(stream) == SMP_PLAYING, "SMP_PLAYING");
    Energy second = MixFrames(rate);
    AIL_stream_ms_position(stream, NULL, &current);
    CHECK(second.left > 0.01 && second.right > 0.01, "not silent: left %.2f right %.2f", second.left, second.right);
    CHECK(current >= 990 && current <= 1010, "after 1 s of mixing: %d ms", current);
    CHECK(AIL_service_stream(stream, 1) >= 0, "service");

    // Past the end and half as much again: an endless stream goes round.
    MixFrames(length - rate + length / 2);
    AIL_stream_ms_position(stream, NULL, &current);
    CHECK(AIL_stream_status(stream) == SMP_PLAYING, "still playing after 1.5 lengths");
    CHECK(abs(current - total / 2) < 30, "wrapped to %d ms (half is %d)", current, total / 2);

    AIL_pause_stream(stream, 1);
    CHECK(AIL_stream_status(stream) == SMP_STOPPED && MixFrames(2048).Total() == 0.0, "paused: SMP_STOPPED, silent");
    AIL_pause_stream(stream, 0);
    CHECK(AIL_stream_status(stream) == SMP_PLAYING && MixFrames(2048).Total() > 0.0, "unpaused");

    AIL_set_stream_ms_position(stream, total / 4);
    AIL_stream_ms_position(stream, NULL, &current);
    CHECK(abs(current - total / 4) <= 1, "position set to %d ms: %d", total / 4, current);

    F32 volume = 0, pan = 0;
    AIL_sample_volume_pan(sample, &volume, &pan);
    AIL_set_sample_volume_pan(sample, 0.25f, pan);
    Energy quiet = MixFrames(rate / 2);
    AIL_set_sample_volume_pan(sample, 1.0f, pan);
    CHECK(volume == 1.0f && pan == 0.5f && quiet.Total() > 0.0, "the stream's sample takes volume and pan");

    // The last play: the stream runs out and the game finds SMP_DONE by polling.
    AIL_set_stream_loop_count(stream, 1);
    Energy tail = MixUntilDone(sample, length * 2);
    AIL_stream_ms_position(stream, NULL, &current);
    CHECK(AIL_stream_status(stream) == SMP_DONE, "SMP_DONE after the last loop");
    CHECK(abs(tail.frames + rate / 2 - (length - length / 4)) <= rate / 20, "the last play ran %d frames to the end",
          tail.frames);
    CHECK(abs(current - total) <= 30, "position at the end: %d of %d ms", current, total);
    AIL_pause_stream(stream, 1);
    CHECK(AIL_stream_status(stream) == SMP_DONE, "pausing a finished stream leaves it SMP_DONE");
    AIL_start_stream(stream);
    CHECK(AIL_stream_status(stream) == SMP_PLAYING && MixFrames(rate).Total() > 0.0, "restarted");
    AIL_close_stream(stream);
    CHECK(MixFrames(1024).Total() == 0.0, "silent after the close");
}

static void Test3D(HDIGDRIVER dig, const std::vector<unsigned char>& wav, int rate) {
    printf("-- 3D sample\n");
    HSAMPLE sample = AIL_allocate_sample_handle(dig);
    CHECK(AIL_set_sample_file(sample, wav.data(), 0) == 1, "set file (size from the header)");
    AIL_set_listener_3D_position(dig, 0, 0, 0);
    AIL_set_listener_3D_orientation(dig, 0, 0, 1, 0, 1, 0);
    AIL_set_3D_rolloff_factor(dig, 1.0f);
    AIL_set_3D_distance_factor(dig, 1.0f);
    AIL_set_3D_doppler_factor(dig, 0.0f);
    AIL_set_sample_3D_distances(sample, 200.0f, 5.0f, 1);
    AIL_set_sample_loop_count(sample, 0);
    AIL_set_sample_volume_pan(sample, 1.0f, 0.5f);

    // From 4 units to the listener's left to 4 to the right, passing 1 unit in front; inside the minimum distance
    // all the way, so only the panning changes.
    const int STEPS = 9;
    double balance[STEPS];
    double energy[STEPS];
    AIL_set_sample_3D_position(sample, -4.0f, 0, 1.0f);
    AIL_start_sample(sample);
    for (int i = 0; i < STEPS; i++) {
        AIL_set_sample_3D_position(sample, -4.0f + i, 0, 1.0f);
        MixFrames(512);  // the gains ramp over one block
        Energy e = MixFrames(rate / 4);
        balance[i] = e.right / e.Total();
        energy[i] = e.Total();
        printf("      x %+d: left %.3f right %.3f\n", -4 + i, e.left, e.right);
    }
    bool rising = true;
    for (int i = 1; i < STEPS; i++) {
        rising = rising && balance[i] > balance[i - 1];
    }
    CHECK(balance[0] < 0.05 && balance[STEPS - 1] > 0.95, "left to right: right share %.3f -> %.3f", balance[0],
          balance[STEPS - 1]);
    CHECK(rising && fabs(balance[STEPS / 2] - 0.5) < 0.01, "the share rises all the way, %.3f in front",
          balance[STEPS / 2]);

    // Straight ahead, at the minimum distance and at 4 times it: the amplitude falls to min / (min + (d - min)).
    AIL_set_sample_3D_position(sample, 0, 0, 5.0f);
    AIL_start_sample(sample);
    Energy nearby = MixFrames(rate / 2);
    AIL_set_sample_3D_position(sample, 0, 0, 20.0f);
    AIL_start_sample(sample);
    Energy far = MixFrames(rate / 2);
    CHECK(fabs(far.Total() / nearby.Total() - 1.0 / 16.0) < 0.002, "4 x the minimum distance: energy ratio %.4f",
          far.Total() / nearby.Total());
    AIL_set_3D_rolloff_factor(dig, 3.0f);
    AIL_start_sample(sample);
    Energy steep = MixFrames(rate / 2);
    AIL_set_3D_rolloff_factor(dig, 1.0f);
    CHECK(fabs(steep.Total() / nearby.Total() - 1.0 / 100.0) < 0.001, "rolloff 3: energy ratio %.4f",
          steep.Total() / nearby.Total());
    AIL_set_sample_3D_position(sample, 0, 0, 201.0f);
    AIL_start_sample(sample);
    CHECK(MixFrames(rate / 2).Total() == 0.0, "silent beyond the maximum distance");

    // A sound facing away, with a 90 degree cone, is at the outer volume.
    AIL_set_sample_3D_position(sample, 0, 0, 5.0f);
    AIL_set_sample_3D_cone(sample, 90.0f, 180.0f, 0.5f);
    AIL_set_sample_3D_orientation(sample, 0, 0, -1, 0, 1, 0);
    AIL_start_sample(sample);
    Energy facing = MixFrames(rate / 2);
    AIL_set_sample_3D_orientation(sample, 0, 0, 1, 0, 1, 0);
    AIL_start_sample(sample);
    Energy away = MixFrames(rate / 2);
    CHECK(fabs(facing.Total() / nearby.Total() - 1.0) < 0.001 && fabs(away.Total() / facing.Total() - 0.25) < 0.001,
          "cone: facing %.3f, away %.3f of it", facing.Total() / nearby.Total(), away.Total() / facing.Total());

    // Doppler: approaching at a tenth of the speed of sound plays 1 / 0.9 times as fast.
    AIL_set_sample_3D_cone(sample, 360.0f, 360.0f, 1.0f);
    AIL_set_3D_doppler_factor(dig, 1.0f);
    AIL_set_sample_3D_velocity_vector(sample, 0, 0, -0.0343f);
    AIL_set_sample_loop_count(sample, 1);
    AIL_start_sample(sample);
    S32 total = 0;
    AIL_sample_ms_position(sample, &total, NULL);
    Energy shifted = MixUntilDone(sample, rate * 10);
    double expected = (double)total * rate / 1000.0 * 0.9;
    CHECK(fabs(shifted.frames - expected) <= 300, "doppler: %d frames (%.0f expected)", shifted.frames, expected);

    // Initialising makes it a 2D sample again.
    AIL_set_sample_file(sample, wav.data(), 0);
    AIL_start_sample(sample);
    Energy plain = MixFrames(rate / 4);
    CHECK(plain.left == plain.right && plain.left > 0.0, "2D again after a new file");
    AIL_release_sample_handle(sample);
}

// The game ships no .mp3, but its sound loader takes them: any one will do here.
static void TestMp3(HDIGDRIVER dig, const char* path, int rate) {
    printf("-- mp3 sample %s\n", path);
    std::vector<unsigned char> mp3 = ReadFile(path);
    HSAMPLE sample = AIL_allocate_sample_handle(dig);
    CHECK(AIL_set_named_sample_file(sample, ".mp3", mp3.data(), (U32)mp3.size(), 0) == 1, "set file");
    S32 total = 0, current = 0;
    AIL_sample_ms_position(sample, &total, NULL);
    CHECK(total > 1000, "length %d ms at %d Hz", total, AIL_sample_playback_rate(sample));
    AIL_start_sample(sample);
    Energy second = MixFrames(rate);
    AIL_sample_ms_position(sample, NULL, &current);
    CHECK(second.Total() > 0.0 && current >= 990 && current <= 1010, "plays: energy %.2f, at %d ms", second.Total(),
          current);
    AIL_set_sample_position(sample, (U32)(mp3.size() / 2));
    AIL_sample_ms_position(sample, NULL, &current);
    CHECK(abs(current - total / 2) < 50, "byte position at half the file: %d ms", current);
    Energy tail = MixUntilDone(sample, (int)((double)total * rate / 1000.0));
    CHECK(AIL_sample_status(sample) == SMP_DONE && abs(tail.frames - (int)((double)total * rate / 2000.0)) < rate / 10,
          "ran %d frames to the end", tail.frames);
    AIL_release_sample_handle(sample);
    TestStream(dig, path, rate);
}

// Through an SDL audio device, in real time: the callback mixes, the sample ends, the latency is plausible.
static void TestDevice(const std::vector<unsigned char>& wav) {
    printf("-- SDL device (driver: %s)\n", getenv("SDL_AUDIODRIVER") ? getenv("SDL_AUDIODRIVER") : "default");
    MilesSetManualMixing(false);
    HDIGDRIVER dig = AIL_open_digital_driver(22050, 16, 2, 0);
    CHECK(dig != NULL, "opened: %s", dig != NULL ? SDL_GetCurrentAudioDriver() : SDL_GetError());
    if (dig == NULL) {
        return;
    }
    CHECK(AIL_open_digital_driver(22050, 16, 2, 0) == NULL, "one driver at a time");
    HSAMPLE sample = AIL_allocate_sample_handle(dig);
    AIL_set_named_sample_file(sample, ".wav", wav.data(), (U32)wav.size(), 0);
    S32 total = 0;
    AIL_sample_ms_position(sample, &total, NULL);
    s_ends = 0;
    AIL_start_sample(sample);
    AIL_register_EOS_callback(sample, OnSampleEnd);
    Uint64 start = SDL_GetTicks();
    S32 latency = 0;
    S32 last = 0;
    bool forward = true;
    while (s_ends == 0 && SDL_GetTicks() - start < (Uint64)total + 3000) {
        S32 current = 0;
        AIL_sample_ms_position(sample, NULL, &current);
        forward = forward && (current >= last || AIL_sample_status(sample) != SMP_PLAYING);
        last = current;
        S32 now = AIL_digital_latency(dig);
        latency = now > latency ? now : latency;
        SDL_Delay(5);
    }
    int elapsed = (int)(SDL_GetTicks() - start);
    CHECK(s_ends == 1 && AIL_sample_status(sample) == SMP_DONE, "the end callback came from the mixer thread");
    CHECK(elapsed > total - 300 && elapsed < total + 1000, "a %d ms sample took %d ms", total, elapsed);
    CHECK(forward, "the position only went forward");
    CHECK(latency > 0 && latency < 500, "latency %d ms", latency);
    CHECK(MilesMixedFrames() > 0, "%llu frames mixed by the callback", (unsigned long long)MilesMixedFrames());
    AIL_close_digital_driver(dig);
    CHECK(AIL_sample_status(sample) == SMP_FREE, "closing the driver frees its samples");
}

int main(int argc, char** argv) {
    if (argc < 2) {
        printf("usage: miles_test <game folder> [an .mp3 file]\n");
        return 2;
    }
    s_gameFolder = argv[1];
    const char* monoPcm = "Assets\\Sounds\\duel\\Bottle-000.wav";
    const char* music = "Assets\\Sounds\\duel\\music\\DuelMusicWin-008.wav";  // stereo 44100 Hz ADPCM
    const char* stereoPcm = "Assets\\Sounds\\sailing\\Rain.wav";
    std::vector<unsigned char> wav = ReadFile(monoPcm);

    const int RATE = 22050;
    AIL_set_redist_directory("miles9");
    AIL_startup();
    CHECK(AIL_set_preference(DIG_DS_MIX_FRAGMENT_CNT, 6) == 48 && AIL_set_preference(DIG_DS_MIX_FRAGMENT_CNT, 6) == 6,
          "preferences are kept");
    MilesSetManualMixing(true);
    HDIGDRIVER dig = AIL_open_digital_driver(RATE, 16, 2, 0);
    CHECK(dig != NULL, "driver opened for manual mixing");
    AIL_set_speaker_configuration(dig, NULL, 0, 1.0f);
    CHECK(AIL_digital_latency(dig) == 0, "no latency without a device");

    TestPool(dig, music);
    TestSample2D(dig, wav, RATE);
    TestStream(dig, music, RATE);
    TestStream(dig, stereoPcm, RATE);
    Test3D(dig, wav, RATE);
    if (argc > 2) {
        TestMp3(dig, argv[2], RATE);
    }
    AIL_close_digital_driver(dig);

    TestDevice(wav);
    AIL_shutdown();
    AIL_shutdown();

    printf("%s: %d failed\n", s_failures == 0 ? "PASSED" : "FAILED", s_failures);
    return s_failures == 0 ? 0 : 1;
}
