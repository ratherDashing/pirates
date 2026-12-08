// Sound file decoders for the mixer: a .wav (PCM or ADPCM) or .mp3, from a memory image or a file, read as
// interleaved float frames a block at a time so that nothing is ever decoded whole.
#pragma once

#include <stddef.h>
#include <stdint.h>

class Decoder {
public:
    virtual ~Decoder() {}
    // -> frames read; fewer than asked only at the end of the sound.
    virtual size_t Read(float* frames, size_t count) = 0;
    virtual bool Seek(uint64_t frame) = 0;

    // Miles measures a sample's position in bytes of the file's sound data; these convert to and from frames.
    uint32_t FrameToByte(uint64_t frame) const;
    uint64_t ByteToFrame(uint32_t byte) const;

    int channels = 1;  // 1 or 2
    int rate = 22050;
    uint64_t totalFrames = 0;
    uint32_t dataBytes = 0;       // size of the sound data in the file
    uint32_t blockBytes = 0;      // one PCM frame or one ADPCM block; 0 when the data has no fixed blocks (MP3)
    uint32_t framesPerBlock = 1;
};

// NULL when the image or file is not a sound these can play. size 0: a .wav image whose size its header gives.
// The image must stay valid for as long as the decoder lives.
Decoder* OpenMemoryDecoder(const void* image, size_t size);
Decoder* OpenFileDecoder(const char* windowsPath);

struct WavInfo {
    int format;
    const void* data;
    uint32_t dataBytes;
    uint32_t rate;
    int bits;
    int channels;
    uint32_t channelMask;
    uint32_t frames;
    uint32_t blockBytes;
};
// Reads the header of a .wav image; false when it is not one.
bool ReadWavInfo(const void* image, WavInfo* info);
