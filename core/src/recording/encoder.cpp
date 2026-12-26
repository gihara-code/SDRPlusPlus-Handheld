#include "encoder.h"

#include <algorithm>
#include <cerrno>
#include <cstring>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#ifdef SDRPP_HAVE_MP3
#include <lame/lame.h>
#endif
#ifdef SDRPP_HAVE_FLAC
#include <FLAC/stream_encoder.h>
#endif

namespace recording {

bool formatAvailable(Format format) {
    switch (format) {
    case Format::WAV: return true;
#ifdef SDRPP_HAVE_MP3
    case Format::MP3: return true;
#endif
#ifdef SDRPP_HAVE_FLAC
    case Format::FLAC: return true;
#endif
    default: return false;
    }
}

const char* formatName(Format format) {
    return format == Format::MP3 ? "MP3" : format == Format::FLAC ? "FLAC" : "WAV";
}

const char* formatExtension(Format format) {
    return format == Format::MP3 ? "mp3" : format == Format::FLAC ? "flac" : "wav";
}

uint64_t bytesPerHour(Format format, const EncoderOptions& options, int sampleRate, int channels) {
    if (format == Format::WAV) { return (uint64_t)sampleRate * channels * 2 * 3600; }
    if (format == Format::MP3) { return (uint64_t)options.mp3Bitrate * 1000 / 8 * 3600; }
    return 0;
}

AudioEncoder::~AudioEncoder() {
    if (file) { std::fclose(file); }
}

bool AudioEncoder::fail(const std::string& text) {
    if (!failed) { errorText = text; }
    failed = true;
    return false;
}

bool AudioEncoder::open(const std::string& path, int sampleRate, int channels, const EncoderOptions& options) {
    if (file || sampleRate <= 0 || channels < 1 || channels > 2) { return fail("invalid format"); }
    rate = sampleRate;
    channelCount = channels;
    file = std::fopen(path.c_str(), "wbx");
    if (!file) { return fail("cannot create file: " + std::string(std::strerror(errno))); }
    if (!begin(options) || failed) {
        release();
        std::fclose(file);
        file = nullptr;
        std::remove(path.c_str());
        return fail("cannot start encoder");
    }
    return true;
}

bool AudioEncoder::put(const void* data, size_t size) {
    if (failed || !file) { return false; }
    if (size && std::fwrite(data, 1, size, file) != size) { return fail("write failed: " + std::string(std::strerror(errno))); }
    position += size;
    written = std::max(written, position);
    return true;
}

bool AudioEncoder::seek(uint64_t target) {
    if (!file || std::fseek(file, (long)target, SEEK_SET)) { return false; }
    position = target;
    return true;
}

bool AudioEncoder::write(const int16_t* stereo, size_t frames) {
    if (failed || !file) { return false; }
    const int16_t* samples = stereo;
    if (channelCount == 1) {
        mixed.resize(frames);
        for (size_t i = 0; i < frames; ++i) { mixed[i] = (int16_t)(((int)stereo[2 * i] + (int)stereo[2 * i + 1]) / 2); }
        samples = mixed.data();
    }
    return encode(samples, frames) && !failed;
}

bool AudioEncoder::sync(bool durable) {
    if (failed || !file) { return false; }
    if (std::fflush(file)) { return fail("write failed: " + std::string(std::strerror(errno))); }
#ifndef _WIN32
    if (durable && fsync(fileno(file))) { return fail("sync failed: " + std::string(std::strerror(errno))); }
#endif
    return true;
}

bool AudioEncoder::close() {
    if (!file) { return false; }
    bool ok = !failed && finish() && !failed;
    if (!ok) { salvage(); }
    release();
    if (std::fflush(file)) { ok = fail("write failed: " + std::string(std::strerror(errno))); }
#ifndef _WIN32
    if (ok && fsync(fileno(file))) { ok = fail("sync failed: " + std::string(std::strerror(errno))); }
#endif
    if (std::fclose(file)) { ok = fail("close failed"); }
    file = nullptr;
    return ok;
}

namespace {

class WavEncoder : public AudioEncoder {
public:
    std::string name() const override { return "PCM"; }
    std::string version() const override { return "WAV PCM 16"; }

    bool sync(bool durable) override {
        // Patch the sizes so an interrupted recording still opens.
        uint64_t end = bytes();
        return header() && seek(end) && AudioEncoder::sync(durable);
    }

protected:
    bool begin(const EncoderOptions&) override { return header(); }

    bool encode(const int16_t* samples, size_t frames) override {
        // The target devices are little endian, like WAV.
        if (!put(samples, frames * channelCount * sizeof(int16_t))) { return false; }
        data += frames * channelCount * sizeof(int16_t);
        return true;
    }

    bool finish() override { return header(); }

    // The header is rewritten in place (no new space needed), with the sizes
    // of what actually reached the file.
    void salvage() override {
        std::clearerr(file);
        std::fflush(file);
        std::clearerr(file);
        if (std::fseek(file, 0, SEEK_END)) { return; }
        long size = std::ftell(file);
        if (size < 44) { return; }
        uint64_t block = (uint64_t)channelCount * 2;
        data = std::min<uint64_t>(data, ((uint64_t)size - 44) / block * block);
        clearFailure();
        header();
    }

private:
    bool header() {
        unsigned char h[44];
        auto u32 = [&](int at, uint32_t value) {
            for (int i = 0; i < 4; ++i) { h[at + i] = (unsigned char)(value >> (8 * i)); }
        };
        auto u16 = [&](int at, uint16_t value) {
            h[at] = (unsigned char)value;
            h[at + 1] = (unsigned char)(value >> 8);
        };
        std::memcpy(h, "RIFF", 4);
        u32(4, (uint32_t)(36 + data));
        std::memcpy(h + 8, "WAVEfmt ", 8);
        u32(16, 16);
        u16(20, 1);
        u16(22, (uint16_t)channelCount);
        u32(24, (uint32_t)rate);
        u32(28, (uint32_t)(rate * channelCount * 2));
        u16(32, (uint16_t)(channelCount * 2));
        u16(34, 16);
        std::memcpy(h + 36, "data", 4);
        u32(40, (uint32_t)data);
        return seek(0) && put(h, sizeof(h));
    }

    uint64_t data = 0;
};

#ifdef SDRPP_HAVE_MP3
class Mp3Encoder : public AudioEncoder {
public:
    ~Mp3Encoder() override { release(); }
    std::string name() const override { return "libmp3lame"; }
    std::string version() const override { return get_lame_version(); }
    int storedSampleRate() const override { return outRate ? outRate : rate; }

protected:
    bool begin(const EncoderOptions& options) override {
        lame = lame_init();
        if (!lame) { return false; }
        lame_set_in_samplerate(lame, rate);
        // Keep the input rate where MPEG audio has it, instead of letting
        // low bit rates resample.
        const int rates[] = { 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000 };
        if (std::find(std::begin(rates), std::end(rates), rate) != std::end(rates)) { lame_set_out_samplerate(lame, rate); }
        lame_set_num_channels(lame, channelCount);
        lame_set_mode(lame, channelCount == 1 ? MONO : JOINT_STEREO);
        lame_set_brate(lame, options.mp3Bitrate);
        lame_set_VBR(lame, vbr_off);
        // LAME's "fast" setting: the CPU belongs to the receiver.
        lame_set_quality(lame, 7);
        lame_set_write_id3tag_automatic(lame, 0);
        if (lame_init_params(lame) < 0) { return false; }
        outRate = lame_get_out_samplerate(lame);
        return true;
    }

    bool encode(const int16_t* samples, size_t frames) override {
        while (frames) {
            size_t count = std::min<size_t>(frames, 4096);
            buffer.resize(count * 5 / 4 + 7200);
            short* input = const_cast<short*>(samples);
            int bytes = channelCount == 1
                ? lame_encode_buffer(lame, input, input, (int)count, buffer.data(), (int)buffer.size())
                : lame_encode_buffer_interleaved(lame, input, (int)count, buffer.data(), (int)buffer.size());
            if (bytes < 0) { return fail("MP3 encoder error " + std::to_string(bytes)); }
            if (!put(buffer.data(), bytes)) { return false; }
            samples += count * channelCount;
            frames -= count;
        }
        return true;
    }

    bool finish() override {
        buffer.resize(7200);
        int bytes = lame_encode_flush(lame, buffer.data(), (int)buffer.size());
        if (bytes < 0 || !put(buffer.data(), bytes)) { return false; }
        // The first frame carries the length: rewrite it with the final one.
        size_t tag = lame_get_lametag_frame(lame, buffer.data(), buffer.size());
        if (tag > 0 && tag <= buffer.size()) {
            uint64_t end = this->bytes();
            return seek(0) && put(buffer.data(), tag) && seek(end);
        }
        return true;
    }

    void release() override {
        if (lame) { lame_close(lame); }
        lame = nullptr;
    }

private:
    lame_t lame = nullptr;
    int outRate = 0;
    std::vector<unsigned char> buffer;
};
#endif

#ifdef SDRPP_HAVE_FLAC
class FlacEncoder : public AudioEncoder {
public:
    ~FlacEncoder() override { release(); }
    std::string name() const override { return "libFLAC"; }
    std::string version() const override { return FLAC__VERSION_STRING; }

protected:
    bool begin(const EncoderOptions& options) override {
        flac = FLAC__stream_encoder_new();
        if (!flac) { return false; }
        bool ok = FLAC__stream_encoder_set_channels(flac, channelCount);
        ok = ok && FLAC__stream_encoder_set_bits_per_sample(flac, 16);
        ok = ok && FLAC__stream_encoder_set_sample_rate(flac, rate);
        ok = ok && FLAC__stream_encoder_set_compression_level(flac, std::clamp(options.flacLevel, 0, 8));
        return ok && FLAC__stream_encoder_init_stream(flac, writeCallback, seekCallback, tellCallback, nullptr, this) ==
            FLAC__STREAM_ENCODER_INIT_STATUS_OK;
    }

    bool encode(const int16_t* samples, size_t frames) override {
        while (frames) {
            size_t count = std::min<size_t>(frames, 4096);
            wide.assign(samples, samples + count * channelCount);
            if (!FLAC__stream_encoder_process_interleaved(flac, wide.data(), (unsigned)count)) { return fail("FLAC encoder error"); }
            samples += count * channelCount;
            frames -= count;
        }
        return true;
    }

    bool finish() override {
        bool ok = FLAC__stream_encoder_finish(flac);
        return ok || fail("FLAC encoder could not finish");
    }

    void release() override {
        if (flac) { FLAC__stream_encoder_delete(flac); }
        flac = nullptr;
    }

private:
    static FLAC__StreamEncoderWriteStatus writeCallback(const FLAC__StreamEncoder*, const FLAC__byte data[], size_t bytes,
        unsigned, unsigned, void* ctx) {
        return ((FlacEncoder*)ctx)->put(data, bytes) ? FLAC__STREAM_ENCODER_WRITE_STATUS_OK : FLAC__STREAM_ENCODER_WRITE_STATUS_FATAL_ERROR;
    }

    static FLAC__StreamEncoderSeekStatus seekCallback(const FLAC__StreamEncoder*, FLAC__uint64 offset, void* ctx) {
        return ((FlacEncoder*)ctx)->seek(offset) ? FLAC__STREAM_ENCODER_SEEK_STATUS_OK : FLAC__STREAM_ENCODER_SEEK_STATUS_ERROR;
    }

    static FLAC__StreamEncoderTellStatus tellCallback(const FLAC__StreamEncoder*, FLAC__uint64* offset, void* ctx) {
        long at = std::ftell(((FlacEncoder*)ctx)->file);
        if (at < 0) { return FLAC__STREAM_ENCODER_TELL_STATUS_ERROR; }
        *offset = (FLAC__uint64)at;
        return FLAC__STREAM_ENCODER_TELL_STATUS_OK;
    }

    FLAC__StreamEncoder* flac = nullptr;
    std::vector<FLAC__int32> wide;
};
#endif

}

std::unique_ptr<AudioEncoder> createEncoder(Format format) {
    switch (format) {
    case Format::WAV: return std::make_unique<WavEncoder>();
#ifdef SDRPP_HAVE_MP3
    case Format::MP3: return std::make_unique<Mp3Encoder>();
#endif
#ifdef SDRPP_HAVE_FLAC
    case Format::FLAC: return std::make_unique<FlacEncoder>();
#endif
    default: return nullptr;
    }
}

}
