#include "decoder.h"

#include <stdio.h>
#include <string.h>

// The decoders read through the callbacks below, so their own stdio paths (which would bypass the game's path
// translation) are left out.
#define DR_WAV_IMPLEMENTATION
#define DR_WAV_NO_STDIO
#define DR_WAV_NO_WCHAR
#include "dr_wav.h"
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include "dr_mp3.h"

// linux/compat/pirates_crt.h: opens a file by its Windows path (backslashes, any letter case).
extern "C" FILE* PiratesFopen(const char* path, const char* mode);

namespace {

const int WAV_TAG_IMA_ADPCM = 0x11;
const int WAV_TAG_MS_ADPCM = 2;

uint32_t ReadU32(const uint8_t* p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint32_t ReadU16(const uint8_t* p) {
    return p[0] | (p[1] << 8);
}

uint32_t AdpcmFramesPerBlock(int format, uint32_t blockBytes, int channels) {
    if (channels <= 0 || blockBytes == 0) {
        return 1;
    }
    if (format == WAV_TAG_IMA_ADPCM && blockBytes >= 4u * channels) {
        return (blockBytes - 4 * channels) * 8 / (4 * channels) + 1;
    }
    if (format == WAV_TAG_MS_ADPCM && blockBytes >= 7u * channels) {
        return (blockBytes - 7 * channels) * 8 / (4 * channels) + 2;
    }
    return 1;
}

size_t FileRead(void* file, void* out, size_t bytes) {
    return fread(out, 1, bytes, (FILE*)file);
}

int FileSeek(void* file, int offset, int origin) {
    return fseek((FILE*)file, offset, origin) == 0;
}

// dr_wav and dr_mp3 have the same callback shapes but each its own enum for the origin.
drwav_bool32 WavFileSeek(void* file, int offset, drwav_seek_origin origin) {
    return FileSeek(file, offset, origin == DRWAV_SEEK_SET ? SEEK_SET : origin == DRWAV_SEEK_CUR ? SEEK_CUR : SEEK_END);
}

drwav_bool32 WavFileTell(void* file, drwav_int64* cursor) {
    *cursor = ftell((FILE*)file);
    return *cursor >= 0;
}

drmp3_bool32 Mp3FileSeek(void* file, int offset, drmp3_seek_origin origin) {
    return FileSeek(file, offset, origin == DRMP3_SEEK_SET ? SEEK_SET : origin == DRMP3_SEEK_CUR ? SEEK_CUR : SEEK_END);
}

drmp3_bool32 Mp3FileTell(void* file, drmp3_int64* cursor) {
    *cursor = ftell((FILE*)file);
    return *cursor >= 0;
}

class WavDecoder : public Decoder {
public:
    ~WavDecoder() override {
        if (m_open) {
            drwav_uninit(&m_wav);
        }
        if (m_file != NULL) {
            fclose(m_file);
        }
    }

    bool Open(const void* image, size_t size, FILE* file) {
        m_file = file;
        if (file != NULL) {
            m_open = drwav_init(&m_wav, FileRead, WavFileSeek, WavFileTell, file, NULL);
        } else {
            m_open = drwav_init_memory(&m_wav, image, size, NULL);
        }
        if (!m_open || m_wav.channels < 1 || m_wav.channels > 2 || m_wav.sampleRate == 0) {
            return false;
        }
        channels = m_wav.channels;
        rate = m_wav.sampleRate;
        totalFrames = m_wav.totalPCMFrameCount;
        dataBytes = (uint32_t)m_wav.dataChunkDataSize;
        blockBytes = m_wav.fmt.blockAlign;
        int format = m_wav.translatedFormatTag;
        if (format == WAV_TAG_IMA_ADPCM || format == WAV_TAG_MS_ADPCM) {
            framesPerBlock = AdpcmFramesPerBlock(format, blockBytes, channels);
        }
        return true;
    }

    size_t Read(float* frames, size_t count) override {
        return (size_t)drwav_read_pcm_frames_f32(&m_wav, count, frames);
    }

    bool Seek(uint64_t frame) override {
        return drwav_seek_to_pcm_frame(&m_wav, frame);
    }

private:
    drwav m_wav;
    bool m_open = false;
    FILE* m_file = NULL;
};

class Mp3Decoder : public Decoder {
public:
    ~Mp3Decoder() override {
        if (m_open) {
            drmp3_uninit(&m_mp3);
        }
        if (m_file != NULL) {
            fclose(m_file);
        }
    }

    bool Open(const void* image, size_t size, FILE* file) {
        m_file = file;
        if (file != NULL) {
            fseek(file, 0, SEEK_END);
            size = ftell(file);
            fseek(file, 0, SEEK_SET);
            m_open = drmp3_init(&m_mp3, FileRead, Mp3FileSeek, Mp3FileTell, NULL, file, NULL);
        } else {
            m_open = drmp3_init_memory(&m_mp3, image, size, NULL);
        }
        if (!m_open || m_mp3.channels < 1 || m_mp3.channels > 2 || m_mp3.sampleRate == 0) {
            return false;
        }
        channels = m_mp3.channels;
        rate = m_mp3.sampleRate;
        // Walks the frame headers of the whole file (no synthesis), then returns to the start. Needed up front:
        // the game takes a position modulo the total length.
        totalFrames = drmp3_get_pcm_frame_count(&m_mp3);
        dataBytes = (uint32_t)size;
        return totalFrames != 0;
    }

    size_t Read(float* frames, size_t count) override {
        return (size_t)drmp3_read_pcm_frames_f32(&m_mp3, count, frames);
    }

    bool Seek(uint64_t frame) override {
        return drmp3_seek_to_pcm_frame(&m_mp3, frame);
    }

private:
    drmp3 m_mp3;
    bool m_open = false;
    FILE* m_file = NULL;
};

template <class D>
Decoder* OpenAs(const void* image, size_t size, FILE* file) {
    D* decoder = new D;
    if (!decoder->Open(image, size, file)) {
        delete decoder;  // closes the file
        return NULL;
    }
    return decoder;
}

bool IsRiff(const uint8_t* header) {
    return memcmp(header, "RIFF", 4) == 0 && memcmp(header + 8, "WAVE", 4) == 0;
}

}  // namespace

uint32_t Decoder::FrameToByte(uint64_t frame) const {
    if (blockBytes != 0) {
        return (uint32_t)(frame / framesPerBlock * blockBytes);
    }
    return totalFrames != 0 ? (uint32_t)(frame * dataBytes / totalFrames) : 0;
}

uint64_t Decoder::ByteToFrame(uint32_t byte) const {
    if (blockBytes != 0) {
        return (uint64_t)(byte / blockBytes) * framesPerBlock;
    }
    return dataBytes != 0 ? (uint64_t)byte * totalFrames / dataBytes : 0;
}

Decoder* OpenMemoryDecoder(const void* image, size_t size) {
    if (image == NULL) {
        return NULL;
    }
    const uint8_t* bytes = (const uint8_t*)image;
    if (size == 0 || size >= 12) {
        if (IsRiff(bytes)) {
            size_t riffSize = (size_t)ReadU32(bytes + 4) + 8;
            return OpenAs<WavDecoder>(image, size == 0 || riffSize < size ? riffSize : size, NULL);
        }
    }
    return size != 0 ? OpenAs<Mp3Decoder>(image, size, NULL) : NULL;
}

Decoder* OpenFileDecoder(const char* windowsPath) {
    FILE* file = PiratesFopen(windowsPath, "rb");
    if (file == NULL) {
        return NULL;
    }
    uint8_t header[12];
    size_t got = fread(header, 1, sizeof(header), file);
    fseek(file, 0, SEEK_SET);
    if (got == sizeof(header) && IsRiff(header)) {
        return OpenAs<WavDecoder>(NULL, 0, file);
    }
    return OpenAs<Mp3Decoder>(NULL, 0, file);
}

bool ReadWavInfo(const void* image, WavInfo* info) {
    const uint8_t* bytes = (const uint8_t*)image;
    if (bytes == NULL || !IsRiff(bytes)) {
        return false;
    }
    memset(info, 0, sizeof(*info));
    const uint8_t* end = bytes + 8 + ReadU32(bytes + 4);
    bool haveFormat = false;
    uint32_t factFrames = 0;
    for (const uint8_t* chunk = bytes + 12; chunk + 8 <= end;) {
        uint32_t size = ReadU32(chunk + 4);
        const uint8_t* body = chunk + 8;
        if (memcmp(chunk, "fmt ", 4) == 0 && size >= 16) {
            info->format = ReadU16(body);
            info->channels = ReadU16(body + 2);
            info->rate = ReadU32(body + 4);
            info->blockBytes = ReadU16(body + 12);
            info->bits = ReadU16(body + 14);
            const int WAV_TAG_EXTENSIBLE = 0xfffe;
            if (info->format == WAV_TAG_EXTENSIBLE && size >= 40) {
                info->channelMask = ReadU32(body + 20);
                info->format = ReadU16(body + 24);
            }
            haveFormat = true;
        } else if (memcmp(chunk, "fact", 4) == 0 && size >= 4) {
            factFrames = ReadU32(body);
        } else if (memcmp(chunk, "data", 4) == 0) {
            if (!haveFormat || info->channels == 0 || info->blockBytes == 0) {
                return false;
            }
            info->data = body;
            info->dataBytes = body + size <= end ? size : (uint32_t)(end - body);
            if (info->format == WAV_TAG_IMA_ADPCM || info->format == WAV_TAG_MS_ADPCM) {
                uint32_t perBlock = AdpcmFramesPerBlock(info->format, info->blockBytes, info->channels);
                info->frames = factFrames != 0 ? factFrames : info->dataBytes / info->blockBytes * perBlock;
            } else {
                info->frames = info->dataBytes / info->blockBytes;
            }
            return true;
        }
        chunk = body + size + (size & 1);
    }
    return false;
}
