#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

// One audio file being written. Encoders take 16-bit stereo frames, as the
// capture buffer holds them, and downmix if the file is mono. Everything here
// runs in the recorder's writer thread.

namespace recording {

enum class Format {
    WAV,
    MP3,
    FLAC
};

struct EncoderOptions {
    int mp3Bitrate = 128; // kbit/s, constant
    int flacLevel = 0;    // 0 (fastest) to 8
};

// False for formats this build has no library for.
bool formatAvailable(Format format);
const char* formatName(Format format);      // "WAV"
const char* formatExtension(Format format); // "wav"
// Bytes per hour of audio; 0 when it cannot be known in advance (FLAC).
uint64_t bytesPerHour(Format format, const EncoderOptions& options, int sampleRate, int channels);

class AudioEncoder {
public:
    virtual ~AudioEncoder();

    // Creates the file; an existing one is never overwritten.
    bool open(const std::string& path, int sampleRate, int channels, const EncoderOptions& options);
    bool write(const int16_t* stereo, size_t frames);
    // Pushes buffered data to the file system, and makes what is on disk
    // playable if the format needs it (WAV header).
    // durable also flushes the file to the medium.
    virtual bool sync(bool durable = false);
    // Finishes the file and flushes it to the medium. False if any of it
    // failed; the file is closed either way.
    bool close();

    uint64_t bytes() const { return written; }
    // Sample rate actually stored (MP3 may not support the input rate).
    virtual int storedSampleRate() const { return rate; }
    virtual std::string name() const = 0;
    virtual std::string version() const = 0;
    const std::string& error() const { return errorText; }

protected:
    virtual bool begin(const EncoderOptions& options) = 0;
    virtual bool encode(const int16_t* samples, size_t frames) = 0;
    virtual bool finish() = 0;
    // Releases library state; safe to call twice.
    virtual void release() {}
    // After a failure: whatever can still be done to leave a readable file.
    virtual void salvage() {}

    bool put(const void* data, size_t size);
    bool seek(uint64_t position);
    bool fail(const std::string& text);
    // Lets salvage() write again; the first error message is kept.
    void clearFailure() { failed = false; }

    FILE* file = nullptr;
    int rate = 0;
    int channelCount = 2;

private:
    std::vector<int16_t> mixed;
    uint64_t position = 0;
    uint64_t written = 0;
    bool failed = false;
    std::string errorText;
};

std::unique_ptr<AudioEncoder> createEncoder(Format format);

}
