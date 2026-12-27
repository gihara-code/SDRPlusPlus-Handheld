// Recorder: WAV/MP3/FLAC files from synthetic audio, pre-recording without
// gaps or repeats, sidecars and index, recovery, and failures (file size
// limit of the process, low space, overload). Writes only under its folder.
// With an argument, keeps the files there for inspection.
#undef NDEBUG
#include <cassert>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <sys/resource.h>
#include <sys/stat.h>

#include <FLAC/stream_decoder.h>

#include "dsp/filter/deephasis.h"
#include "dsp/routing/splitter.h"
#include "dsp/sink/handler_sink.h"
#include "recording/recorder.h"

namespace fs = std::filesystem;
using nlohmann::json;
using namespace recording;

constexpr int RATE = 48000;

static std::string readAll(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream out;
    out << file.rdbuf();
    return out.str();
}

// A ramp that identifies every frame: left = frame modulo 20000, right = its
// negative, so order, gaps and repeats show in the file.
static void push(Recorder& recorder, uint64_t& next, double seconds) {
    size_t frames = (size_t)(seconds * RATE);
    std::vector<float> audio(960 * 2);
    for (size_t done = 0; done < frames;) {
        size_t count = std::min<size_t>(960, frames - done);
        for (size_t i = 0; i < count; ++i, ++next) {
            float value = (float)(next % 20000) / 32767.0f;
            audio[2 * i] = value;
            audio[2 * i + 1] = -value;
        }
        recorder.push(audio.data(), count);
        done += count;
    }
}

static void waitIdle(Recorder& recorder) {
    for (int i = 0; recorder.active(); ++i) {
        assert(i < 3000);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

static StartRequest request(const fs::path& directory, Format format, int channels) {
    StartRequest r;
    r.directory = directory.string();
    r.format = format;
    r.channels = channels;
    r.label = "99.700MHz_WFM_R\xc3\xa1" "dio/..:X";
    r.context = { { "rf", { { "tuned_frequency_hz", 99700000 }, { "mode", "WFM" } } }, { "station", { { "name", "R\xc3\xa1" "dio" } } },
        { "location", nullptr } };
    return r;
}

static uint32_t le32(const std::string& data, size_t at) {
    uint32_t value;
    std::memcpy(&value, data.data() + at, 4);
    return value;
}

struct Decoded {
    std::vector<int32_t> samples;
    unsigned channels = 0, rate = 0;
};

static FLAC__StreamDecoderWriteStatus decoded(const FLAC__StreamDecoder*, const FLAC__Frame* frame, const FLAC__int32* const buffer[], void* ctx) {
    Decoded* out = (Decoded*)ctx;
    out->channels = frame->header.channels;
    out->rate = frame->header.sample_rate;
    for (unsigned i = 0; i < frame->header.blocksize; ++i) {
        for (unsigned c = 0; c < frame->header.channels; ++c) { out->samples.push_back(buffer[c][i]); }
    }
    return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}

static void decodeError(const FLAC__StreamDecoder*, FLAC__StreamDecoderErrorStatus, void*) { assert(!"corrupt FLAC"); }

// Counts MPEG-1 layer III frames and checks bit rate and channel mode.
static int mp3Frames(const std::string& data, int bitrate, bool mono) {
    const int rates[] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 };
    int frames = 0;
    for (size_t at = 0; at + 4 <= data.size();) {
        const unsigned char* h = (const unsigned char*)data.data() + at;
        assert(h[0] == 0xff && (h[1] & 0xfe) == 0xfa);
        assert(rates[h[2] >> 4] == bitrate);
        assert(((h[2] >> 2) & 3) == 1); // 48 kHz
        assert(((h[3] >> 6) == 3) == mono);
        at += 144 * bitrate * 1000 / RATE + ((h[2] >> 1) & 1);
        ++frames;
    }
    return frames;
}

// The sidecar, its index line and the audio file must agree.
static json check(const fs::path& directory, const Status& status, const std::string& reason) {
    assert(status.reason == reason);
    fs::path audio = directory / status.file;
    fs::path sidecar = audio;
    sidecar.replace_extension(".json");
    json document = json::parse(readAll(sidecar));
    assert(document["schema"] == SCHEMA_NAME && document["schema_version"] == SCHEMA_VERSION);
    assert(document["audio_file"] == status.file && document["metadata_file"] == sidecar.filename().string());
    assert(document["recording_id"].get<std::string>().size() == 36);
    assert(document["session_id"] == status.sessionId);
    assert(document["finalization"]["reason"] == reason);
    assert(document["size_bytes"].get<uint64_t>() == fs::file_size(audio));
    assert(document["location"].is_null());
    assert(!fs::exists(sidecar.string() + ".tmp"));
    return document;
}

static int indexLines(const fs::path& directory) {
    std::istringstream lines(readAll(directory / INDEX_FILE));
    std::string line;
    int count = 0;
    while (std::getline(lines, line)) {
        json entry = json::parse(line);
        assert(entry["recording_id"].is_string() && entry["audio_file"].is_string());
        ++count;
    }
    return count;
}

// Every WAV of a session in part order: the left channel, checked against the
// sidecars (same session, consecutive parts).
struct Parts {
    std::vector<int16_t> left;
    std::vector<std::string> reasons;
    std::vector<int> rates;
    std::vector<size_t> frames; // per part
    uint64_t dropped = 0;
    int count = 0;
};

static Parts readParts(const fs::path& directory, const std::string& extension = "wav") {
    std::map<int, json> byPart;
    for (const auto& entry : fs::directory_iterator(directory)) {
        if (entry.path().extension() != ".json") { continue; }
        json document = json::parse(readAll(entry.path()), nullptr, false);
        if (document.is_object() && document.contains("part")) { byPart[document["part"].get<int>()] = document; }
    }
    Parts out;
    std::string session;
    for (auto& [part, document] : byPart) {
        assert(part == ++out.count);
        if (session.empty()) { session = document["session_id"]; }
        assert(document["session_id"] == session);
        const json& why = document["finalization"]["reason"];
        out.reasons.push_back(why.is_string() ? why.get<std::string>() : "");
        out.rates.push_back(document["audio"]["sample_rate_hz"]);
        out.dropped += document["audio"]["dropped_samples"].get<uint64_t>();
        size_t before = out.left.size();
        if (extension != "wav") { continue; }
        std::string data = readAll(directory / document["audio_file"].get<std::string>());
        assert(le32(data, 24) == document["audio"]["sample_rate_hz"].get<uint32_t>());
        for (size_t at = 44; at + 4 <= data.size(); at += 4) {
            int16_t sample;
            std::memcpy(&sample, &data[at], 2);
            out.left.push_back(sample);
        }
        out.frames.push_back(out.left.size() - before);
    }
    return out;
}

static void checkRamp(const std::vector<int16_t>& samples, uint64_t first) {
    for (size_t i = 0; i < samples.size(); ++i) { assert(samples[i] == (int)((first + i) % 20000)); }
}

// REC-02: shutdown with a pre-record that needs many parts saves all of it.
static void shutdownTail(const fs::path& base) {
    fs::path directory = base / "tail";
    uint64_t next = 0;
    size_t lineBytes = 0;
    for (bool userStopFirst : { false, true }) {
        fs::remove_all(directory);
        Recorder recorder;
        assert(recorder.configure(RATE, 1));
        next = 0;
        push(recorder, next, 1.0);
        StartRequest r = request(directory, Format::WAV, 2);
        r.maxFileBytes = 24000;
        assert(recorder.start(r));
        if (userStopFirst) { recorder.stop("user"); }
        recorder.shutdown();
        assert(!recorder.tailPending() && !recorder.active());
        assert(recorder.status().error.empty() && recorder.status().droppedFrames == 0);
        Parts parts = readParts(directory);
        assert(parts.count > 2 && parts.left.size() == RATE);
        checkRamp(parts.left, 0);
        assert(parts.reasons.back() == (userStopFirst ? "user" : "shutdown"));
        for (int i = 0; i + 1 < parts.count; ++i) { assert(parts.reasons[i] == "size_limit"); }
        assert(recorder.release() && !recorder.tailPending());
        std::istringstream lines(readAll(directory / INDEX_FILE));
        std::string line;
        std::getline(lines, line);
        lineBytes = line.size() + 1;
    }

    // Ordinary stop, and a cut exactly at the limit: one file, then nothing owed.
    {
        fs::remove_all(directory);
        Recorder recorder;
        assert(recorder.configure(RATE, 0));
        StartRequest r = request(directory, Format::WAV, 2);
        r.maxFileBytes = 44 + 4096 * 4;
        assert(recorder.start(r));
        next = 0;
        std::vector<float> none;
        push(recorder, next, 4096.0 / RATE);
        recorder.stop("user");
        recorder.shutdown();
        Parts parts = readParts(directory);
        assert(parts.left.size() == 4096 && !recorder.tailPending() && recorder.status().error.empty());
        checkRamp(parts.left, 0);
    }

    // A part that fails in the middle of the tail (here the index reaches the
    // file size limit of the process on the second part): explicit error, no loop.
    {
        fs::remove_all(directory);
        fs::create_directories(directory);
        const rlim_t limit = 40000;
        std::ofstream(directory / INDEX_FILE) << std::string(limit - lineBytes - lineBytes / 2, ' ') << "\n";
        std::signal(SIGXFSZ, SIG_IGN);
        rlimit old = {};
        getrlimit(RLIMIT_FSIZE, &old);
        rlimit small = { limit, old.rlim_max };
        Recorder recorder;
        assert(recorder.configure(RATE, 1));
        next = 0;
        push(recorder, next, 1.0);
        StartRequest r = request(directory, Format::WAV, 2);
        r.maxFileBytes = 24000;
        setrlimit(RLIMIT_FSIZE, &small);
        assert(recorder.start(r));
        recorder.shutdown();
        setrlimit(RLIMIT_FSIZE, &old);
        assert(!recorder.status().error.empty() && !recorder.tailPending() && !recorder.active());
        assert(recorder.status().part == 2);
        assert(recorder.release());
    }
    fs::remove_all(directory);
}

// REC-01: the audio path as the program builds it (producer stream, splitter,
// tap), with the rate changing while a block of the old one is still in transit.
struct Pipeline {
    dsp::stream<dsp::stereo_t> produced, tap;
    dsp::routing::Splitter<dsp::stereo_t> splitter;
    dsp::sink::Handler<dsp::stereo_t> handler;
    Recorder& recorder;
    std::atomic<uint64_t> delivered{ 0 };
    uint64_t sent = 0;

    Pipeline(Recorder& recorder) : recorder(recorder) {
        splitter.init(&produced);
        splitter.bindStream(&tap);
        handler.init(&tap, [](dsp::stereo_t* data, int count, void* ctx) {
            Pipeline* self = (Pipeline*)ctx;
            self->recorder.push((const float*)data, count, self->tap.readFormat);
            self->delivered += count;
        }, this);
        splitter.start();
        handler.start();
    }

    void send(int blocks, int rate) {
        produced.writeFormat = rate;
        for (int b = 0; b < blocks; ++b) {
            for (int i = 0; i < 960; ++i, ++sent) {
                float value = (float)(sent % 20000) / 32767.0f;
                produced.writeBuf[i] = { value, -value };
            }
            assert(produced.swap(960));
        }
    }

    void settle() {
        for (int i = 0; delivered < sent; ++i) {
            assert(i < 3000);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
};

// What RecordingUI::update does when a file finishes.
static void nextPart(Recorder& recorder, StartRequest& r) {
    waitIdle(recorder);
    assert(recorder.configure(recorder.nextSampleRate(), 0));
    ++r.part;
    assert(recorder.start(r));
}

static void rateChange(const fs::path& base, Format format, int from, int to, bool stopWhileWaiting) {
    fs::path directory = base / "rate";
    fs::remove_all(directory);
    Recorder recorder;
    assert(recorder.configure(from, 0));
    StartRequest r = request(directory, format, 2);
    r.sessionId = makeUuid();
    assert(recorder.start(r));
    Pipeline pipeline(recorder);
    pipeline.send(20, from);
    pipeline.settle();
    pipeline.splitter.stop();
    pipeline.send(1, from); // still on its way when the output changes
    pipeline.produced.writeFormat = to;
    pipeline.splitter.start();
    pipeline.send(10, to);
    pipeline.settle();
    if (stopWhileWaiting) {
        recorder.stop("user");
        assert(recorder.tailPending());
        recorder.shutdown();
    }
    else {
        nextPart(recorder, r);
        pipeline.send(10, to);
        pipeline.settle();
        recorder.stop("user");
        waitIdle(recorder);
    }
    assert(recorder.status().error.empty() && recorder.status().droppedFrames == 0);
    uint64_t total = (stopWhileWaiting ? 31 : 41) * 960;
    Parts parts = readParts(directory, formatExtension(format));
    assert(parts.count == 2);
    assert(parts.rates[0] == from && parts.rates[1] == to);
    assert(parts.reasons[0] == "format_change" && parts.reasons[1] == "user");
    if (format == Format::WAV) {
        assert(parts.left.size() == total);
        checkRamp(parts.left, 0);
    }
    else {
        std::map<uint32_t, Decoded> files; // by first sample
        for (const auto& entry : fs::directory_iterator(directory)) {
            if (entry.path().extension() != ".flac") { continue; }
            Decoded out;
            FLAC__StreamDecoder* decoder = FLAC__stream_decoder_new();
            assert(FLAC__stream_decoder_init_file(decoder, entry.path().c_str(), decoded, nullptr, decodeError, &out) ==
                FLAC__STREAM_DECODER_INIT_STATUS_OK);
            assert(FLAC__stream_decoder_process_until_end_of_stream(decoder));
            FLAC__stream_decoder_delete(decoder);
            files[out.samples.at(0)] = out;
        }
        assert(files.size() == 2);
        uint64_t at = 0;
        int index = 0;
        for (auto& [first, out] : files) {
            assert((int)out.rate == parts.rates[index++]);
            for (size_t i = 0; i < out.samples.size(); i += 2, ++at) { assert(out.samples[i] == (int)(at % 20000)); }
        }
        assert(at == total);
    }
    fs::remove_all(directory);
}

// REC-01 edge cases: there and back before the next file opens (with the loss
// counted), and another change after a stop that is still waiting.
static void rateBounce(const fs::path& base) {
    for (bool stopFirst : { false, true }) {
        fs::path directory = base / "bounce";
        fs::remove_all(directory);
        Recorder recorder;
        assert(recorder.configure(48000, 0));
        StartRequest r = request(directory, Format::WAV, 2);
        r.sessionId = makeUuid();
        assert(recorder.start(r));
        std::vector<float> audio(960 * 2, 0.25f);
        recorder.push(audio.data(), 960, 48000);
        recorder.push(audio.data(), 960, 44100);
        if (stopFirst) { recorder.stop("user"); }
        recorder.push(audio.data(), 960, stopFirst ? 32000 : 48000);
        recorder.shutdown(); // must return
        assert(!recorder.active() && !recorder.tailPending() && recorder.status().error.empty());
        Parts parts = readParts(directory);
        assert(parts.count == 2 && parts.left.size() == 2 * 960);
        assert(parts.rates[0] == 48000 && parts.rates[1] == (stopFirst ? 44100 : 48000));
        assert(recorder.status().droppedFrames == (stopFirst ? 0u : 960u));
        fs::remove_all(directory);
    }
}

// REC-01: the real de-emphasis block with a block of the old rate still waiting
// at its input when the output rate changes. The filter runs here too, with the
// coefficient of each block's own rate: every numbered frame must be in the
// file once, in order, filtered for the rate it is stored at.
static void deemphasisBoundary(const fs::path& base, int from, int to) {
    constexpr double TAU = 50e-6;
    constexpr int BLOCK = 960, BEFORE = 20, AFTER = 10;
    fs::path directory = base / "deemphasis";
    fs::remove_all(directory);
    Recorder recorder;
    assert(recorder.configure(from, 0));
    StartRequest r = request(directory, Format::WAV, 2);
    r.sessionId = makeUuid();
    assert(recorder.start(r));

    dsp::stream<dsp::stereo_t> resampled, tap;
    dsp::filter::Deemphasis<dsp::stereo_t> deemp;
    deemp.init(&resampled, TAU, from);
    dsp::routing::Splitter<dsp::stereo_t> splitter(&deemp.out);
    splitter.bindStream(&tap);
    struct Sink {
        Recorder& recorder;
        dsp::stream<dsp::stereo_t>& tap;
        std::atomic<int> delivered{ 0 };
    } sink{ recorder, tap };
    dsp::sink::Handler<dsp::stereo_t> handler;
    handler.init(&tap, [](dsp::stereo_t* data, int count, void* ctx) {
        Sink* sink = (Sink*)ctx;
        sink->recorder.push((const float*)data, count, sink->tap.readFormat);
        sink->delivered += count;
    }, &sink);
    resampled.writeFormat = deemp.out.writeFormat = from;
    deemp.start();
    splitter.start();
    handler.start();

    std::vector<int16_t> expected;
    float last = 0.0f;
    int sent = 0;
    auto send = [&](int blocks, int rate) {
        float dt = 1.0f / (float)rate, alpha = dt / ((float)TAU + dt);
        for (int b = 0; b < blocks; ++b) {
            for (int i = 0; i < BLOCK; ++i, ++sent) {
                float value = (float)(sent % 4000) * 8.0f / 32767.0f;
                resampled.writeBuf[i] = { value, -value };
                last = alpha * value + (1 - alpha) * last;
                expected.push_back((int16_t)std::lround(last * 32767.0f));
            }
            assert(resampled.swap(BLOCK));
        }
    };
    auto settle = [&]() {
        for (int i = 0; sink.delivered < sent; ++i) {
            assert(i < 3000);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    };

    send(BEFORE, from);
    settle();
    deemp.stop();
    send(1, from); // left waiting at the input of the filter
    // What the radio does while the audio chain is stopped.
    deemp.setSamplerate(to);
    resampled.writeFormat = deemp.out.writeFormat = to;
    deemp.start();
    send(AFTER, to);
    settle();
    nextPart(recorder, r);
    send(AFTER, to);
    settle();
    recorder.stop("user");
    waitIdle(recorder);
    assert(recorder.status().error.empty() && recorder.status().droppedFrames == 0);

    Parts parts = readParts(directory);
    assert(parts.count == 2 && parts.rates[0] == from && parts.rates[1] == to);
    assert(parts.reasons[0] == "format_change" && parts.reasons[1] == "user");
    assert(parts.frames[0] == (BEFORE + 1) * BLOCK); // the waiting block kept its rate
    assert(parts.left.size() == expected.size());
    for (size_t i = 0; i < expected.size(); ++i) { assert(std::abs(parts.left[i] - expected[i]) <= 1); }
    handler.stop();
    splitter.stop();
    deemp.stop();
    fs::remove_all(directory);
}

// REC-01/REC-02: after a split by size the rate goes away and comes back before
// the next part opens. The tail still in the buffer is written before what
// arrived later; the short stretch at the other rate is counted as dropped.
static void bounceBetweenParts(const fs::path& base) {
    fs::path directory = base / "between";
    fs::remove_all(directory);
    Recorder recorder;
    assert(recorder.configure(48000, 1));
    uint64_t next = 0;
    push(recorder, next, 1.0);
    StartRequest r = request(directory, Format::WAV, 2);
    r.sessionId = makeUuid();
    r.maxFileBytes = 24000;
    assert(recorder.start(r));
    waitIdle(recorder);
    assert(recorder.status().reason == "size_limit");
    std::vector<float> other(2048 * 2, -0.5f);
    recorder.push(other.data(), 2048, 44100);
    std::vector<float> audio(1024 * 2);
    for (int i = 0; i < 1024; ++i, ++next) {
        audio[2 * i] = (float)(next % 20000) / 32767.0f;
        audio[2 * i + 1] = -audio[2 * i];
    }
    recorder.push(audio.data(), 1024, 48000);
    recorder.shutdown();
    assert(!recorder.tailPending() && !recorder.active() && recorder.status().error.empty());
    Parts parts = readParts(directory);
    assert(parts.count > 2 && parts.left.size() == 49024);
    checkRamp(parts.left, 0);
    for (int rate : parts.rates) { assert(rate == 48000); }
    assert(parts.dropped == 2048);
    assert(parts.reasons.back() == "shutdown");
    assert(recorder.status().part == parts.count && recorder.status().sessionId == r.sessionId);
    fs::remove_all(directory);
}

int main(int argc, char** argv) {
    fs::path directory = argc > 1 ? fs::path(argv[1]) : fs::path("recording-test");
    fs::remove_all(directory);
    fs::create_directories(directory);
    uint64_t next = 0;
    int files = 0;

    // WAV mono and stereo, with 5 s of history: it starts exactly 5 s before
    // the request and continues without a gap.
    for (int channels : { 2, 1 }) {
        Recorder recorder;
        assert(recorder.configure(RATE, 5));
        push(recorder, next, 12.0);
        assert(std::abs(recorder.prerollAvailable() - 5.0) < 0.001);
        uint64_t first = next - 5 * RATE;
        assert(recorder.start(request(directory, Format::WAV, channels)));
        assert(!recorder.start(request(directory, Format::WAV, channels)));
        assert(!recorder.configure(RATE, 0) && !recorder.release());
        for (int i = 0; i < 4; ++i) {
            push(recorder, next, 0.5);
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        recorder.addEvent("frequency_change", { { "from_hz", 1 }, { "to_hz", 2 } });
        recorder.stop("user");
        waitIdle(recorder);
        Status status = recorder.status();
        assert(status.error.empty());
        json document = check(directory, status, "user");
        ++files;
        assert(document["state"] == "complete" && document["finalization"]["finalized"] == true);
        assert(document["audio"]["channels"] == channels && document["audio"]["dropped_samples"] == 0);
        assert(std::abs(document["audio"]["preroll_recorded_s"].get<double>() - 5.0) < 0.001);
        assert(std::abs(document["time"]["duration_s"].get<double>() - 7.0) < 0.001);
        assert(std::abs(document["events"][0]["position_s"].get<double>() - 7.0) < 0.001);
        std::string data = readAll(directory / status.file);
        size_t frames = 7 * RATE;
        assert(data.substr(0, 4) == "RIFF" && le32(data, 40) == frames * channels * 2 && data.size() == 44 + frames * channels * 2);
        const int16_t* samples = (const int16_t*)(data.data() + 44);
        for (size_t i = 0; i < frames; ++i) {
            int expected = (int)((first + i) % 20000);
            if (channels == 2) { assert(samples[2 * i] == expected && samples[2 * i + 1] == -expected); }
            else { assert(samples[i] == 0); }
        }

        // Restarting at once must not repeat what the first file holds.
        assert(recorder.prerollAvailable() < 0.001);
    }

    // History lengths are bounded and discarded on demand.
    {
        Recorder recorder;
        for (int seconds : { 5, 10, 30, 60 }) {
            assert(recorder.configure(RATE, seconds));
            push(recorder, next, seconds + 3.0);
            assert(std::abs(recorder.prerollAvailable() - seconds) < 0.001);
            recorder.discardPreroll();
            assert(recorder.prerollAvailable() == 0.0);
        }
        // 60 s of history reaches the file whole.
        push(recorder, next, 61.0);
        uint64_t first = next - 60 * RATE;
        assert(recorder.start(request(directory, Format::WAV, 2)));
        push(recorder, next, 1.0);
        recorder.stop("user");
        waitIdle(recorder);
        Status status = recorder.status();
        check(directory, status, "user");
        ++files;
        std::string data = readAll(directory / status.file);
        assert(data.size() == 44 + 61 * RATE * 4);
        const int16_t* samples = (const int16_t*)(data.data() + 44);
        for (size_t i = 0; i < 61 * RATE; ++i) { assert(samples[2 * i] == (int)((first + i) % 20000)); }
    }

    for (int level : { 0, 3, 5, 8 }) {
        for (int channels : { 1, 2 }) {
            Recorder recorder;
            assert(recorder.configure(RATE, 0));
            StartRequest r = request(directory, Format::FLAC, channels);
            r.options.flacLevel = level;
            uint64_t first = next;
            assert(recorder.start(r));
            push(recorder, next, 3.0);
            recorder.stop("user");
            waitIdle(recorder);
            Status status = recorder.status();
            json document = check(directory, status, "user");
            ++files;
            assert(document["audio"]["encoder"] == "libFLAC" && document["audio"]["flac_level"] == level);
            Decoded out;
            FLAC__StreamDecoder* decoder = FLAC__stream_decoder_new();
            assert(FLAC__stream_decoder_init_file(decoder, (directory / status.file).c_str(), decoded, nullptr, decodeError, &out) ==
                FLAC__STREAM_DECODER_INIT_STATUS_OK);
            assert(FLAC__stream_decoder_process_until_end_of_stream(decoder));
            FLAC__stream_decoder_delete(decoder);
            assert(out.channels == (unsigned)channels && out.rate == RATE && out.samples.size() == (size_t)3 * RATE * channels);
            for (size_t i = 0; i < 3 * RATE; ++i) {
                int expected = channels == 2 ? (int)((first + i) % 20000) : 0;
                assert(out.samples[i * channels] == expected);
            }
        }
    }

    for (int bitrate : { 64, 96, 128, 192, 256, 320 }) {
        for (int channels : { 1, 2 }) {
            Recorder recorder;
            assert(recorder.configure(RATE, 0));
            StartRequest r = request(directory, Format::MP3, channels);
            r.options.mp3Bitrate = bitrate;
            assert(recorder.start(r));
            push(recorder, next, 3.0);
            recorder.stop("user");
            waitIdle(recorder);
            Status status = recorder.status();
            json document = check(directory, status, "user");
            ++files;
            assert(document["audio"]["encoder"] == "libmp3lame" && document["audio"]["bitrate_kbps"] == bitrate);
            assert(document["audio"]["sample_rate_hz"] == RATE && document["audio"]["bits_per_sample"].is_null());
            int frames = mp3Frames(readAll(directory / status.file), bitrate, channels == 1);
            assert(frames * 1152 >= 3 * RATE && frames * 1152 < 3 * RATE + 4 * 1152);
        }
    }

    // Names: sanitized, never reused.
    assert(sanitizeName("a/b: c..") == "ab_c" && sanitizeName("..") == "recording");
    assert(frequencyLabel(99700000) == "99.700MHz" && frequencyLabel(9650000) == "9.650MHz");
    assert(frequencyLabel(7123400) == "7.1234MHz");
    assert(uniqueStem(directory.string(), "nothing") == "nothing");
    assert(maidenhead(-23.5505, -46.6333) == "GG66qk");
    std::string uuid = makeUuid();
    assert(uuid.size() == 36 && uuid[14] == '4' && uuid != makeUuid());

    assert(indexLines(directory) == files);
    std::string index = readAll(directory / INDEX_FILE);
    assert(rebuildIndex(directory.string()) == files);
    assert(indexLines(directory) == files);
    assert(rebuildIndex(directory.string()) == files); // no duplicates

    // Shutdown while recording closes the file.
    {
        Recorder recorder;
        assert(recorder.configure(RATE, 0));
        assert(recorder.start(request(directory, Format::WAV, 2)));
        push(recorder, next, 1.0);
        recorder.shutdown();
        Status status = recorder.status();
        check(directory, status, "shutdown");
        ++files;
    }

    // An interruption: the sidecar still says "recording" and the WAV header
    // is stale. Recovery marks it and repairs the header.
    {
        std::string audio(44 + 48000 * 4, '\0');
        std::memcpy(&audio[0], "RIFF", 4);
        std::ofstream(directory / "cut.wav", std::ios::binary) << audio;
        json document = { { "schema", SCHEMA_NAME }, { "schema_version", SCHEMA_VERSION }, { "recording_id", makeUuid() },
            { "state", "recording" }, { "audio_file", "cut.wav" }, { "metadata_file", "cut.json" },
            { "time", { { "start_utc", "2026-12-26T00:00:00.000Z" }, { "duration_s", 0.5 } } },
            { "audio", { { "sample_rate_hz", 48000 }, { "channels", 2 } } } };
        std::ofstream(directory / "cut.json") << document.dump();
        std::ofstream(directory / "other.json") << "{ not json";
        // A line cut by a power loss does not swallow the next entry.
        std::ofstream(directory / INDEX_FILE, std::ios::app) << "{\"recording_id\":\"cu";
        assert(recoverInterrupted(directory.string()) == 1);
        json recovered = json::parse(readAll(directory / "cut.json"));
        assert(recovered["state"] == "incomplete" && recovered["finalization"]["recovered"] == true);
        assert(recovered["time"]["duration_s"] == 1.0 && recovered["size_bytes"] == audio.size());
        assert(le32(readAll(directory / "cut.wav"), 40) == 48000 * 4);
        assert(indexLines(directory) == ++files);
        assert(recoverInterrupted(directory.string()) == 0);
    }

    // Low space: refused before writing anything.
    {
        Recorder recorder;
        assert(recorder.configure(RATE, 0));
        StartRequest r = request(directory, Format::WAV, 2);
        r.minFreeBytes = ~0ull;
        assert(recorder.start(r));
        waitIdle(recorder);
        assert(recorder.status().reason == "disk_full" && !recorder.status().error.empty());
    }
    // A directory that cannot exist.
    {
        Recorder recorder;
        assert(recorder.configure(RATE, 0));
        StartRequest r = request(directory, Format::WAV, 2);
        r.directory = (directory / "cut.wav" / "below").string();
        assert(recorder.start(r));
        waitIdle(recorder);
        assert(recorder.status().reason == "directory_unavailable");
    }
    // Size limit: the file closes properly.
    {
        Recorder recorder;
        assert(recorder.configure(RATE, 0));
        StartRequest r = request(directory, Format::WAV, 2);
        r.maxFileBytes = 100000;
        assert(recorder.start(r));
        push(recorder, next, 2.0);
        waitIdle(recorder);
        json document = check(directory, recorder.status(), "size_limit");
        assert(document["state"] == "complete");
        // The next part starts at the sample after the last one, without pre-record.
        std::string first = readAll(directory / recorder.status().file);
        // A retune while the split is being closed does not drop that audio.
        recorder.discardPreroll();
        push(recorder, next, 0.5);
        r.maxFileBytes = 2000000000ull;
        r.part = 2;
        assert(recorder.start(r));
        recorder.stop("user");
        waitIdle(recorder);
        std::string second = readAll(directory / recorder.status().file);
        int16_t last, start;
        std::memcpy(&last, &first[first.size() - 4], 2);
        std::memcpy(&start, &second[44], 2);
        assert((int16_t)(last + 1) == start);
    }
    // Stopping while a full file is being closed: one more file takes the audio
    // up to that moment, and ends there.
    {
        Recorder recorder;
        assert(recorder.configure(RATE, 0));
        StartRequest r = request(directory, Format::WAV, 2);
        r.maxFileBytes = 100000;
        bool caught = false;
        for (int attempt = 0; attempt < 20 && !caught; ++attempt) {
            assert(recorder.start(r));
            push(recorder, next, 2.0);
            while (recorder.active() && recorder.status().state != Status::State::Finalizing) {}
            recorder.stop("user");
            caught = recorder.tailPending();
            waitIdle(recorder);
            if (!caught) { recorder.abandonSplit(); }
        }
        assert(caught);
        std::string first = readAll(directory / recorder.status().file);
        push(recorder, next, 1.0); // after the stop: not part of the file
        r.maxFileBytes = 2000000000ull;
        r.part = 2;
        assert(recorder.start(r));
        waitIdle(recorder);
        assert(recorder.status().reason == "user" && !recorder.tailPending());
        std::string second = readAll(directory / recorder.status().file);
        int16_t last, start;
        std::memcpy(&last, &first[first.size() - 4], 2);
        std::memcpy(&start, &second[44], 2);
        assert((int16_t)((last + 1) % 20000) == start);
        assert(second.size() - 44 + first.size() - 44 == 2 * RATE * 4);
    }
    // The writer cannot keep up: audio is dropped and the file is closed, the
    // capture side never waits.
    {
        Recorder recorder;
        assert(recorder.configure(RATE, 0));
        assert(recorder.start(request(directory, Format::FLAC, 2)));
        push(recorder, next, 120.0);
        waitIdle(recorder);
        json document = check(directory, recorder.status(), "overload");
        assert(document["state"] == "incomplete" && document["audio"]["dropped_samples"].get<uint64_t>() > 2 * RATE);
    }
    // Capture gain: audio above full scale keeps its shape, and the sidecar
    // says how much it was lowered.
    {
        Recorder recorder;
        recorder.setGain(-12.0f);
        assert(recorder.configure(RATE, 0));
        assert(recorder.start(request(directory, Format::WAV, 1)));
        std::vector<float> loud(RATE * 2, 2.0f);
        recorder.push(loud.data(), RATE);
        recorder.stop("user");
        waitIdle(recorder);
        Status status = recorder.status();
        json document = json::parse(readAll((directory / status.file).replace_extension(".json")));
        assert(document["audio"]["capture_gain_db"] == -12.0);
        assert(document["audio"]["clipped_samples"] == 0);
        std::string wav = readAll(directory / status.file);
        int sample = (int16_t)((unsigned char)wav[44] | ((unsigned char)wav[45] << 8));
        assert(std::abs(sample - 16461) <= 2);
        ++files;
    }

    // Write failure: the process may not grow a file past 64 KiB.
    {
        std::signal(SIGXFSZ, SIG_IGN);
        rlimit old = {};
        getrlimit(RLIMIT_FSIZE, &old);
        rlimit small = { 65536, old.rlim_max };
        Recorder recorder;
        assert(recorder.configure(RATE, 0));
        assert(recorder.start(request(directory, Format::WAV, 2)));
        setrlimit(RLIMIT_FSIZE, &small);
        for (int i = 0; i < 30 && recorder.active(); ++i) {
            push(recorder, next, 0.2);
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
        }
        waitIdle(recorder);
        setrlimit(RLIMIT_FSIZE, &old);
        Status status = recorder.status();
        assert(status.reason == "write_error" && !status.error.empty());
        json document = json::parse(readAll((directory / status.file).replace_extension(".json")));
        assert(document["state"] == "incomplete" && document["finalization"]["finalized"] == false);
        // The header still describes what reached the file.
        std::string wav = readAll(directory / status.file);
        assert(le32(wav, 40) == (wav.size() - 44) / 4 * 4);
    }

    shutdownTail(directory);
    rateBounce(directory);
    deemphasisBoundary(directory, 48000, 44100);
    deemphasisBoundary(directory, 44100, 48000);
    bounceBetweenParts(directory);

    for (Format format : { Format::WAV, Format::FLAC }) {
        for (bool stopWhileWaiting : { false, true }) {
            rateChange(directory, format, 48000, 44100, stopWhileWaiting);
            rateChange(directory, format, 44100, 48000, stopWhileWaiting);
        }
    }

    if (argc <= 1) { fs::remove_all(directory); }
    std::printf("recording: ok\n");
    return 0;
}
