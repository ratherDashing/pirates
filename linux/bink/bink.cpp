// The Bink calls the game makes (include/bink.h), on FFmpeg's demuxer and decoders. The sound goes to the game's
// mixer (linux/miles) as the Windows game's does: there is no audio device of Bink's own.
//
// The game polls: every 20 ms it asks BinkWait whether the current frame is due, and if so decompresses, copies and
// presents it and moves on. So the video follows a monotonic clock started with the first frame, and the sound is
// decoded on the game's thread about a second ahead of that clock into a voice of the mixer (miles_pcm.h), which
// plays it on its own.
//
// Compiled without the Windows compatibility headers: only FFmpeg, SDL's clock, the mixer's plain C interface and
// the C++ library are used here.
#include "bink_internal.h"
#include "miles_pcm.h"

#include <SDL3/SDL.h>
#include <cstdarg>
#include <cstdio>
#include <deque>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>

// linux/compat/pirates_crt.h (which is not included: it renames fopen).
const char* PiratesUnixPath(const char* windowsPath);
}

namespace {

// How far ahead of the picture the sound is decoded: more than any hitch the game has between two polls.
const double kSoundLeadSeconds = 1.0;
// How much more than the lead the mixer may have waiting. It has more only when it plays behind the clock (a
// device that started late or runs slow); the mixer then drops the oldest, so the sound is never later than this.
const double kSoundLateSeconds = 0.25;
const S32 kNormalVolume = 32768;

char s_error[256] = "";
// The Miles digital driver given to BinkSetSoundSystem; null (no call, or no driver) for silent movies.
void* s_milesDriver = nullptr;

void SetError(const char* format, ...) {
    va_list args;
    va_start(args, format);
    vsnprintf(s_error, sizeof(s_error), format, args);
    va_end(args);
}

struct Movie {
    BINK api;  // first: an HBINK is a pointer to this

    AVFormatContext* file = nullptr;
    AVPacket* packet = nullptr;
    bool fileEnded = false;

    int videoStream = -1;
    AVCodecContext* video = nullptr;
    AVFrame* picture = nullptr;
    // Read while looking for sound packets, in file order.
    std::deque<AVPacket*> videoPackets;

    // The picture in the format BinkCopyToBuffer was last asked for.
    SwsContext* scaler = nullptr;
    AVPixelFormat convertedFormat = AV_PIX_FMT_NONE;
    uint8_t* converted[4] = {};
    int convertedPitch[4] = {};

    int soundStream = -1;
    AVCodecContext* sound = nullptr;
    AVFrame* soundFrame = nullptr;
    SwrContext* resampler = nullptr;
    MilesPcmVoice* voice = nullptr;
    int soundRate = 0;  // the mixer's, which the sound is resampled to
    std::vector<float> samples;
    uint64_t soundFrames = 0;  // stereo frames at soundRate decoded: the sound's position in the movie
    float soundPeak = 0.0f;

    bool started = false;
    uint64_t startNs = 0;
};

Movie* FromHandle(HBINK bnk) {
    return reinterpret_cast<Movie*>(bnk);
}

double SecondsPlayed(const Movie* movie) {
    return movie->started ? (SDL_GetTicksNS() - movie->startNs) * 1e-9 : 0.0;
}

double FrameSeconds(const Movie* movie) {
    return (double)movie->api.FrameRateDiv / movie->api.FrameRate;
}

AVCodecContext* OpenDecoder(AVStream* stream) {
    const AVCodec* codec = avcodec_find_decoder(stream->codecpar->codec_id);
    if (codec == nullptr) {
        return nullptr;
    }
    AVCodecContext* context = avcodec_alloc_context3(codec);
    if (avcodec_parameters_to_context(context, stream->codecpar) < 0 || avcodec_open2(context, codec, nullptr) < 0) {
        avcodec_free_context(&context);
    }
    return context;
}

// Sound is optional: without a mixer to play it (or a track) the movie plays silent.
void OpenSound(Movie* movie) {
    movie->soundStream = av_find_best_stream(movie->file, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    if (movie->soundStream < 0) {
        return;
    }
    movie->voice = MilesPcmOpen(s_milesDriver, &movie->soundRate);
    if (movie->voice != nullptr) {
        movie->sound = OpenDecoder(movie->file->streams[movie->soundStream]);
    }
    // To what the mixer's voice takes: interleaved stereo floats at the mixer's rate.
    const AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
    if (movie->sound != nullptr
        && swr_alloc_set_opts2(&movie->resampler, &stereo, AV_SAMPLE_FMT_FLT, movie->soundRate,
                               &movie->sound->ch_layout, movie->sound->sample_fmt, movie->sound->sample_rate, 0,
                               nullptr) >= 0
        && swr_init(movie->resampler) >= 0) {
        movie->soundFrame = av_frame_alloc();
        return;
    }
    swr_free(&movie->resampler);
    avcodec_free_context(&movie->sound);
    MilesPcmClose(movie->voice);
    movie->voice = nullptr;
    movie->soundStream = -1;
}

void DecodeSound(Movie* movie, AVPacket* packet) {
    if (avcodec_send_packet(movie->sound, packet) < 0) {
        return;
    }
    const int rate = movie->soundRate;
    const int queueLimit = (int)((kSoundLeadSeconds + kSoundLateSeconds) * rate);
    while (avcodec_receive_frame(movie->sound, movie->soundFrame) >= 0) {
        int room = swr_get_out_samples(movie->resampler, movie->soundFrame->nb_samples);
        if (room <= 0) {
            continue;
        }
        movie->samples.resize((size_t)room * 2);
        uint8_t* out = reinterpret_cast<uint8_t*>(movie->samples.data());
        int count = swr_convert(movie->resampler, &out, room,
                                const_cast<const uint8_t**>(movie->soundFrame->extended_data),
                                movie->soundFrame->nb_samples);
        if (count <= 0) {
            continue;
        }
        for (int i = 0; i < count * 2; i++) {
            float level = SDL_fabsf(movie->samples[i]);
            if (level > movie->soundPeak) {
                movie->soundPeak = level;
            }
        }
        movie->soundFrames += count;
        // After a stall longer than the lead (the voice ran dry and the clock went on), sound whose time has
        // passed is dropped rather than played late, which brings the sound back to the picture.
        if ((double)movie->soundFrames / rate >= SecondsPlayed(movie)) {
            MilesPcmWrite(movie->voice, movie->samples.data(), count, queueLimit);
        }
    }
}

// Reads one packet: sound is decoded at once, video is queued. -> false at the end of the file
bool ReadPacket(Movie* movie) {
    if (movie->fileEnded) {
        return false;
    }
    if (av_read_frame(movie->file, movie->packet) < 0) {
        movie->fileEnded = true;
        return false;
    }
    if (movie->packet->stream_index == movie->videoStream) {
        movie->videoPackets.push_back(av_packet_clone(movie->packet));
    } else if (movie->packet->stream_index == movie->soundStream) {
        DecodeSound(movie, movie->packet);
    }
    av_packet_unref(movie->packet);
    return true;
}

void KeepSoundAhead(Movie* movie) {
    if (movie->soundStream < 0) {
        return;
    }
    const double wanted = SecondsPlayed(movie) + kSoundLeadSeconds;
    while ((double)movie->soundFrames / movie->soundRate < wanted && ReadPacket(movie)) {
    }
}

// Every frame is needed to decode the next, so they are decoded in order whatever happens to the picture.
bool DecodeNextPicture(Movie* movie) {
    while (movie->videoPackets.empty()) {
        if (!ReadPacket(movie)) {
            return false;
        }
    }
    AVPacket* packet = movie->videoPackets.front();
    movie->videoPackets.pop_front();
    bool decoded = avcodec_send_packet(movie->video, packet) >= 0
                   && avcodec_receive_frame(movie->video, movie->picture) >= 0;
    av_packet_free(&packet);
    return decoded;
}

// -> the picture converted to the format, in movie->converted
bool ConvertPicture(Movie* movie, AVPixelFormat format) {
    const AVFrame* picture = movie->picture;
    if (movie->convertedFormat != format) {
        sws_freeContext(movie->scaler);
        av_freep(&movie->converted[0]);
        movie->convertedFormat = AV_PIX_FMT_NONE;
        movie->scaler = sws_getContext(picture->width, picture->height, (AVPixelFormat)picture->format, picture->width,
                                       picture->height, format, SWS_POINT, nullptr, nullptr, nullptr);
        if (movie->scaler == nullptr) {
            return false;
        }
        // Bink's YUV is BT.601, video range except in the latest revision of the format (the decoder says which).
        // RGB comes out full range; YUY2 stays video range, which is what a D3D YUY2 surface is taken to be.
        const int* bt601 = sws_getCoefficients(SWS_CS_ITU601);
        sws_setColorspaceDetails(movie->scaler, bt601, picture->color_range == AVCOL_RANGE_JPEG, bt601,
                                 format == AV_PIX_FMT_BGRA, 0, 1 << 16, 1 << 16);
        if (av_image_alloc(movie->converted, movie->convertedPitch, picture->width, picture->height, format, 16) < 0) {
            return false;
        }
        movie->convertedFormat = format;
    }
    return sws_scale(movie->scaler, picture->data, picture->linesize, 0, picture->height, movie->converted,
                     movie->convertedPitch) > 0;
}

void FreeMovie(Movie* movie) {
    MilesPcmClose(movie->voice);  // what it still had queued is not played
    for (AVPacket* packet : movie->videoPackets) {
        av_packet_free(&packet);
    }
    sws_freeContext(movie->scaler);
    av_freep(&movie->converted[0]);
    swr_free(&movie->resampler);
    av_frame_free(&movie->soundFrame);
    av_frame_free(&movie->picture);
    av_packet_free(&movie->packet);
    avcodec_free_context(&movie->sound);
    avcodec_free_context(&movie->video);
    avformat_close_input(&movie->file);
    delete movie;
}

}  // namespace

HBINK BinkOpen(const char* name, U32 flags) {
    av_log_set_level(AV_LOG_ERROR);
    const char* path = PiratesUnixPath(name);
    Movie* movie = new Movie();
    movie->api = {};
    if (avformat_open_input(&movie->file, path, nullptr, nullptr) < 0) {
        SetError("Error opening file: %s", path);
        FreeMovie(movie);
        return nullptr;
    }
    avformat_find_stream_info(movie->file, nullptr);
    movie->videoStream = av_find_best_stream(movie->file, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    AVStream* stream = movie->videoStream >= 0 ? movie->file->streams[movie->videoStream] : nullptr;
    if (stream != nullptr) {
        movie->video = OpenDecoder(stream);
    }
    // The Bink demuxer gives the stream one tick per frame: its duration is the frame count.
    if (movie->video == nullptr || stream->duration <= 0 || stream->avg_frame_rate.num <= 0
        || stream->avg_frame_rate.den <= 0) {
        SetError("Not a Bink file: %s", path);
        FreeMovie(movie);
        return nullptr;
    }
    movie->packet = av_packet_alloc();
    movie->picture = av_frame_alloc();

    BINK& api = movie->api;
    api.Width = movie->video->width;
    api.Height = movie->video->height;
    api.Frames = (U32)stream->duration;
    api.FrameNum = 1;
    api.FrameRate = stream->avg_frame_rate.num;
    api.FrameRateDiv = stream->avg_frame_rate.den;
    api.OpenFlags = flags;
    for (unsigned int i = 0; i < movie->file->nb_streams; i++) {
        api.NumTracks += movie->file->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO;
    }
    if (s_milesDriver != nullptr) {
        OpenSound(movie);
    }
    return &movie->api;
}

void BinkClose(HBINK bnk) {
    if (bnk != nullptr) {
        FreeMovie(FromHandle(bnk));
    }
}

char* BinkGetError(void) {
    return s_error;
}

S32 BinkWait(HBINK bnk) {
    Movie* movie = FromHandle(bnk);
    if (movie == nullptr || !movie->started) {
        return 0;
    }
    KeepSoundAhead(movie);
    // Each frame has its own time on the clock, so late polls do not add up.
    return SecondsPlayed(movie) < (movie->api.FrameNum - 1) * FrameSeconds(movie);
}

S32 BinkDoFrame(HBINK bnk) {
    Movie* movie = FromHandle(bnk);
    if (movie == nullptr) {
        return 0;
    }
    BINK& api = movie->api;
    if (!movie->started) {
        // Sound for the first second is in the voice before it and the clock start together.
        KeepSoundAhead(movie);
        movie->started = true;
        // As if the earlier frames had been shown on time, should the first frame decoded not be frame 1.
        movie->startNs = SDL_GetTicksNS() - (uint64_t)((api.FrameNum - 1) * FrameSeconds(movie) * 1e9);
        MilesPcmStart(movie->voice);
    }
    while (api.LastFrameNum < api.FrameNum) {
        if (!DecodeNextPicture(movie)) {
            // The picture stays as it was; the frame still counts, so the game gets to the movie's end.
            api.ReadError = 1;
        }
        api.LastFrameNum++;
    }
    KeepSoundAhead(movie);
    return 0;
}

S32 BinkCopyToBuffer(HBINK bnk, void* dest, S32 destpitch, U32 destheight, U32 destx, U32 desty, U32 flags) {
    Movie* movie = FromHandle(bnk);
    if (movie == nullptr || dest == nullptr || movie->picture->data[0] == nullptr || desty >= destheight) {
        return 1;
    }
    AVPixelFormat format;
    int pixelBytes;
    switch (flags & BINKSURFACEMASK) {
        case BINKSURFACE32:
            format = AV_PIX_FMT_BGRA;
            pixelBytes = 4;
            break;
        case BINKSURFACEYUY2:
            format = AV_PIX_FMT_YUYV422;
            pixelBytes = 2;
            break;
        default:
            return 1;
    }
    if (!ConvertPicture(movie, format)) {
        return 1;
    }
    // The buffer's width is not known, only its height: rows below it are left out.
    U32 rows = movie->api.Height;
    if (rows > destheight - desty) {
        rows = destheight - desty;
    }
    const size_t rowBytes = (size_t)movie->api.Width * pixelBytes;
    uint8_t* to = static_cast<uint8_t*>(dest) + (ptrdiff_t)desty * destpitch + (size_t)destx * pixelBytes;
    const uint8_t* from = movie->converted[0];
    for (U32 row = 0; row < rows; row++) {
        memcpy(to, from, rowBytes);
        to += destpitch;
        from += movie->convertedPitch[0];
    }
    return 0;
}

void BinkNextFrame(HBINK bnk) {
    Movie* movie = FromHandle(bnk);
    if (movie != nullptr && movie->api.FrameNum < movie->api.Frames) {
        movie->api.FrameNum++;
    }
}

void BinkSetVolume(HBINK bnk, U32 trackid, S32 volume) {
    Movie* movie = FromHandle(bnk);
    if (movie == nullptr || movie->voice == nullptr || trackid != 0) {
        return;
    }
    if (volume < 0) {
        volume = 0;
    } else if (volume > 2 * kNormalVolume) {
        volume = 2 * kNormalVolume;
    }
    MilesPcmSetGain(movie->voice, (float)volume / kNormalVolume);
}

// Only Miles plays here; with anything else, or no driver, the movies opened from now on are silent.
S32 BinkSetSoundSystem(BINKSNDSYSOPEN open, uintptr_t param) {
    s_milesDriver = open == BinkOpenMiles ? reinterpret_cast<void*>(param) : nullptr;
    return 1;
}

BINKSNDOPEN BinkOpenMiles(uintptr_t param) {
    (void)param;
    return nullptr;
}

BINKSNDOPEN BinkOpenDirectSound(uintptr_t param) {
    (void)param;
    return nullptr;
}

bool BinkTestSoundStats(HBINK bnk, uint64_t* sampleFrames, float* peak) {
    Movie* movie = FromHandle(bnk);
    *sampleFrames = movie->soundFrames;
    *peak = movie->soundPeak;
    return movie->voice != nullptr;
}

bool BinkTestSoundClock(HBINK bnk, double* soundSeconds, double* queuedSeconds, double* clockSeconds) {
    Movie* movie = FromHandle(bnk);
    if (movie->voice == nullptr) {
        return false;
    }
    int queued = MilesPcmQueuedFrames(movie->voice);
    *soundSeconds = (double)(movie->soundFrames - queued) / movie->soundRate;
    *queuedSeconds = (double)queued / movie->soundRate;
    *clockSeconds = SecondsPlayed(movie);
    return true;
}
