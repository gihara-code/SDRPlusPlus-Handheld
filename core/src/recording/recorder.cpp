#include "recorder.h"

#include <utils/flog.h>
#include <utils/thread_name.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

#ifdef __linux__
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using nlohmann::json;

namespace recording {

bool Recorder::configure(int sampleRate, int prerollSeconds) {
    std::lock_guard<std::mutex> control(controlMutex);
    std::lock_guard<std::mutex> lock(mutex);
    if (recording || sampleRate <= 0 || sampleRate > 768000) { return false; }
    prerollSeconds = std::clamp(prerollSeconds, 0, 60);
    size_t frames = (size_t)sampleRate * (prerollSeconds + HEADROOM_SECONDS);
    // A rest still has to be written: the buffer stays as it is, and audio held
    // for later waits its turn. Only another rate cannot do without a new one.
    if (carry && tail && tailEnd > historyStart) { return sampleRate == rate; }
    if (sampleRate != rate || prerollSeconds != preroll || frames != capacity) {
        ring.assign(frames * 2, 0);
        ring.shrink_to_fit();
        capacity = frames;
        rate = sampleRate;
        preroll = prerollSeconds;
        historyStart = writeCount;
        carry = tail = false;
        // Losses of the recording being continued still belong to its next file.
        if (!pendingSession) { carryDropped = 0; }
    }
    if (pendingRate == sampleRate) {
        // The audio that arrived at this rate while the old file was closing.
        size_t count = std::min(pending.size() / 2, capacity);
        historyStart = writeCount;
        for (size_t done = 0; done < count;) {
            size_t at = (size_t)((writeCount + done) % capacity);
            size_t part = std::min(count - done, capacity - at);
            std::memcpy(&ring[at * 2], &pending[done * 2], part * 2 * sizeof(int16_t));
            done += part;
        }
        if (pendingSession) {
            carry = true;
            tail = pendingTail;
            tailEnd = writeCount + std::min(pendingTailFrames, count);
            tailReason = pendingReason;
        }
        writeCount += count;
        dropPending();
    }
    return true;
}

void Recorder::dropPending() {
    std::vector<int16_t>().swap(pending);
    pendingRate = 0;
    pendingSession = pendingTail = false;
    pendingTailFrames = 0;
}

int Recorder::nextSampleRate() const {
    std::lock_guard<std::mutex> lock(mutex);
    if (carry && tail && tailEnd > historyStart) { return rate; }
    return pendingRate ? pendingRate : rate;
}

bool Recorder::ratesTagged() const {
    std::lock_guard<std::mutex> lock(mutex);
    return tagged;
}

void Recorder::convert(int16_t* out, const float* in, size_t samples) const {
    for (size_t i = 0; i < samples; ++i) {
        float value = std::min(std::max(in[i] * gainScale, -32768.0f), 32767.0f);
        out[i] = (int16_t)(value + (value >= 0.0f ? 0.5f : -0.5f));
    }
}

bool Recorder::release() {
    std::lock_guard<std::mutex> control(controlMutex);
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (recording) { return false; }
        std::vector<int16_t>().swap(ring);
        capacity = 0;
        rate = 0;
        preroll = 0;
        historyStart = writeCount;
        carry = tail = false;
        carryDropped = 0;
        dropPending();
    }
    if (writer.joinable()) { writer.join(); }
    return true;
}

int Recorder::sampleRate() const {
    std::lock_guard<std::mutex> lock(mutex);
    return rate;
}

int Recorder::prerollSeconds() const {
    std::lock_guard<std::mutex> lock(mutex);
    return preroll;
}

bool Recorder::allocated() const {
    std::lock_guard<std::mutex> lock(mutex);
    return capacity != 0;
}

void Recorder::setGain(float db) {
    std::lock_guard<std::mutex> lock(mutex);
    if (db == gainDb) { return; }
    gainDb = db;
    gainScale = 32767.0f * std::pow(10.0f, db / 20.0f);
    if (recording && !stopping && !finalizing) { appendEvent("capture_gain", { { "gain_db", db } }); }
}

void Recorder::push(const float* stereo, size_t frames, int blockRate) {
    std::lock_guard<std::mutex> lock(mutex);
    if (!capacity) { return; }
    tagged = blockRate > 0;
    if (blockRate > 0 && (blockRate != rate || (pendingRate && (recording || pendingSession)))) {
        if (recording && !stopping && !finalizing) {
            appendEvent("audio_sample_rate_change", { { "from_hz", rate }, { "to_hz", blockRate } });
            stopping = true;
            stopReason = "format_change";
            stopCount = writeCount;
            historyStart = stopCount;
            pendingSession = true;
            wake.notify_one();
        }
        else if (carry) {
            // Between two parts of the same recording: what the full file left
            // behind, still at the old rate, is written first.
            pendingSession = true;
            if (!tail) {
                tail = true;
                tailEnd = writeCount;
                tailReason = "format_change";
            }
        }
        // Stopped while waiting: what arrives now is not part of the recording,
        // and a further change must not replace what still has to be saved.
        if (pendingTail && blockRate != pendingRate) { return; }
        if (blockRate != pendingRate) {
            // Changed again before the last rate could be used: that audio is lost.
            carryDropped += pending.size() / 2;
            pending.clear();
            pendingRate = blockRate;
            pendingTailFrames = 0;
        }
        size_t limit = (size_t)blockRate * HEADROOM_SECONDS;
        size_t take = std::min(frames, limit - std::min(limit, pending.size() / 2));
        size_t at = pending.size();
        pending.resize(at + take * 2);
        convert(pending.data() + at, stereo, take * 2);
        carryDropped += frames - take;
        return;
    }
    // Back to the configured rate without ever using the other one.
    if (pendingRate && !recording) { dropPending(); }
    size_t take = std::min(frames, capacity);
    if (recording) {
        size_t space = capacity - (size_t)(writeCount - readCount);
        take = std::min(take, space);
        if (!stopping) { dropped += frames - take; }
        else if (carry && !tail) { carryDropped += frames - take; }
    }
    size_t done = 0;
    while (done < take) {
        size_t at = (size_t)((writeCount + done) % capacity);
        size_t count = std::min(take - done, capacity - at);
        convert(&ring[at * 2], stereo + done * 2, count * 2);
        done += count;
    }
    writeCount += take;
    if (recording && writeCount - readCount >= (uint64_t)rate / 10) { wake.notify_one(); }
}

void Recorder::discardPreroll() {
    std::lock_guard<std::mutex> lock(mutex);
    if (carry || (pendingRate && pendingSession)) { return; }
    historyStart = writeCount;
    dropPending();
}

bool Recorder::tailPending() const {
    std::lock_guard<std::mutex> lock(mutex);
    if (carry && tail && tailEnd > historyStart) { return true; }
    return pendingSession && pendingTail && pendingTailFrames > 0;
}

void Recorder::abandonSplit() {
    std::lock_guard<std::mutex> lock(mutex);
    if (!carry && !pendingSession) { return; }
    dropPending();
    carry = tail = false;
    carryDropped = 0;
    historyStart = writeCount;
}

double Recorder::prerollAvailable() const {
    std::lock_guard<std::mutex> lock(mutex);
    if (!rate) { return 0.0; }
    return (double)std::min<uint64_t>(writeCount - historyStart, (uint64_t)preroll * rate) / rate;
}

uint64_t Recorder::capturedFrames() const {
    std::lock_guard<std::mutex> lock(mutex);
    return writeCount;
}

bool Recorder::start(const StartRequest& value) {
    std::lock_guard<std::mutex> control(controlMutex);
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (recording) { return false; }
        if (!capacity) {
            result.error = "no audio stream";
            return false;
        }
        if (!formatAvailable(value.format)) {
            result.error = std::string(formatName(value.format)) + " is not available in this build";
            return false;
        }
    }
    if (writer.joinable()) { writer.join(); }
    std::lock_guard<std::mutex> lock(mutex);
    request = value;
    request.channels = std::clamp(request.channels, 1, 2);
    uint64_t wanted = carry ? capacity : (uint64_t)preroll * rate;
    uint64_t end = carry && tail ? tailEnd : writeCount;
    uint64_t included = std::min({ end - historyStart, wanted, (uint64_t)capacity });
    prerollFrames = carry ? 0 : included;
    bool ending = carry && tail;
    dropped = inherited = carry ? carryDropped : 0;
    carryDropped = 0;
    carry = tail = false;
    fileStart = readCount = end - included;
    startTime = std::chrono::system_clock::now() - std::chrono::milliseconds(included * 1000 / rate);
    endTime = startTime;
    fileFrames = 0;
    peak = squareSum = 0.0;
    clipped = 0;
    fileGainDb = gainDb;
    events = json::array();
    eventsTruncated = false;
    finalizing = false;
    stopping = ending;
    stopCount = end;
    stopReason = ending ? tailReason : std::string();
    if (ending) { historyStart = stopCount; }
    recording = true;
    recordingId = makeUuid();
    if (request.sessionId.empty()) { request.sessionId = makeUuid(); }
    result.error.clear();
    result.reason.clear();
    result.file.clear();
    result.path.clear();
    result.bytes = 0;
    result.sessionId = request.sessionId;
    result.part = request.part;
    writer = std::thread(&Recorder::run, this);
    return true;
}

void Recorder::stop(const std::string& reason) {
    std::lock_guard<std::mutex> lock(mutex);
    if (!recording || stopping) {
        if (pendingSession && pendingRate && !pendingTail) {
            pendingTail = true;
            pendingTailFrames = pending.size() / 2;
            pendingReason = reason;
        }
        if (carry && !tail) {
            tail = true;
            tailEnd = writeCount;
            tailReason = reason;
        }
        return;
    }
    stopping = true;
    stopReason = reason;
    stopCount = writeCount;
    // What comes next is history for the next file; what is here already is
    // in this one and must not be repeated.
    historyStart = stopCount;
    wake.notify_one();
}

void Recorder::shutdown(const std::string& reason) {
    stop(reason);
    auto wait = [this]() {
        std::lock_guard<std::mutex> control(controlMutex);
        if (writer.joinable()) { writer.join(); }
    };
    wait();
    // Stopped while a full file was being closed: save the rest too, in as many
    // parts as it takes.
    while (tailPending()) {
        Status last = status();
        if (!last.error.empty() || last.reason == "disk_full") { break; }
        StartRequest next;
        {
            std::lock_guard<std::mutex> lock(mutex);
            next = request;
        }
        ++next.part;
        // Always: audio held for the next file only reaches the buffer here,
        // even when its rate is the current one again.
        if (!configure(nextSampleRate(), prerollSeconds())) { break; }
        if (!start(next)) { break; }
        wait();
        std::lock_guard<std::mutex> lock(mutex);
        if (!fileFrames) { break; } // no progress: do not spin
    }
    std::lock_guard<std::mutex> lock(mutex);
    uint64_t left = carry && tail && tailEnd > historyStart ? tailEnd - historyStart : 0;
    if (pendingSession && pendingTail) { left += pendingTailFrames; }
    if (left) {
        if (result.error.empty()) { result.error = "the end of the recording could not be saved"; }
        flog::error("Recorder: {0} frames left unsaved: {1}", left, result.error);
        dropPending();
        carry = tail = false;
        historyStart = writeCount;
    }
}

double Recorder::positionSeconds() const {
    if (!rate) { return 0.0; }
    uint64_t end = stopping ? stopCount : writeCount;
    // writeCount never counted the dropped frames.
    int64_t frames = (int64_t)(end - fileStart);
    return recording ? std::max<int64_t>(frames, 0) / (double)rate : (double)fileFrames / rate;
}

Status Recorder::status() const {
    std::lock_guard<std::mutex> lock(mutex);
    Status status = result;
    status.state = !recording ? Status::State::Idle : (finalizing || stopping) ? Status::State::Finalizing : Status::State::Recording;
    status.seconds = positionSeconds();
    status.droppedFrames = dropped;
    return status;
}

bool Recorder::active() const {
    std::lock_guard<std::mutex> lock(mutex);
    return recording;
}

void Recorder::updateContext(const json& context) {
    std::lock_guard<std::mutex> lock(mutex);
    if (recording) { request.context = context; }
}

void Recorder::appendEvent(const std::string& type, const json& details) {
    if ((int)events.size() >= MAX_EVENTS) {
        eventsTruncated = true;
        return;
    }
    json event = details.is_object() ? details : json::object();
    event["type"] = type;
    event["utc"] = isoUtc(std::chrono::system_clock::now());
    event["position_s"] = std::round(positionSeconds() * 1000.0) / 1000.0;
    events.push_back(event);
}

void Recorder::addEvent(const std::string& type, const json& details) {
    std::lock_guard<std::mutex> lock(mutex);
    if (recording && !finalizing) { appendEvent(type, details); }
}

json Recorder::document(const std::string& state, const std::string& reason, bool finalized) {
    std::lock_guard<std::mutex> lock(mutex);
    double duration = rate ? (double)fileFrames / rate : 0.0;
    double prerollSeconds = rate ? (double)prerollFrames / rate : 0.0;
    auto decibels = [](double value) { return value > 0.0 ? json(std::round(200.0 * std::log10(value)) / 10.0) : json(); };

    json out = request.context.is_object() ? request.context : json::object();
    out["schema"] = SCHEMA_NAME;
    out["schema_version"] = SCHEMA_VERSION;
    out["recording_id"] = recordingId;
    out["session_id"] = request.sessionId;
    out["part"] = request.part;
    out["state"] = state;
    out["finalization"] = { { "reason", reason.empty() ? json() : json(reason) }, { "finalized", finalized }, { "recovered", false } };
    out["audio_file"] = stem + "." + formatExtension(request.format);
    out["metadata_file"] = stem + ".json";
    out["size_bytes"] = encoder ? encoder->bytes() : result.bytes;
    out["time"] = {
        { "start_utc", isoUtc(startTime) },
        { "end_utc", finalized ? json(isoUtc(endTime)) : json() },
        { "utc_offset_minutes", utcOffsetMinutes(startTime) },
        { "duration_s", duration },
    };

    json audio = {
        { "format", formatName(request.format) },
        { "encoder", encoder ? json(encoder->name()) : json() },
        { "encoder_version", encoder ? json(encoder->version()) : json() },
        { "bitrate_kbps", request.format == Format::MP3 ? json(request.options.mp3Bitrate) : json() },
        { "flac_level", request.format == Format::FLAC ? json(request.options.flacLevel) : json() },
        { "sample_rate_hz", encoder ? encoder->storedSampleRate() : rate },
        { "input_sample_rate_hz", rate },
        { "channels", request.channels },
        { "bits_per_sample", request.format == Format::MP3 ? json() : json(16) },
        { "duration_s", duration },
        { "capture_gain_db", fileGainDb },
        { "preroll_configured_s", preroll },
        { "preroll_recorded_s", std::min(prerollSeconds, duration) },
        { "dropped_samples", dropped },
        { "peak_dbfs", decibels(peak) },
        { "rms_dbfs", decibels(fileFrames ? std::sqrt(squareSum / (2.0 * fileFrames)) : 0.0) },
        { "clipped_samples", clipped },
    };
    out["audio"] = audio;
    out["events"] = events;
    out["events_truncated"] = eventsTruncated;
    return out;
}

bool Recorder::writeDocument(const std::string& state, const std::string& reason, bool finalized, bool durable) {
    json out = document(state, reason, finalized);
    std::string path = (fs::path(request.directory) / (stem + ".json")).string();
    return writeAtomic(path, out.dump(2, ' ', false, json::error_handler_t::replace) + "\n", durable);
}

bool Recorder::openFile(TimePoint start) {
    std::error_code error;
    fs::create_directories(request.directory, error);
    if (!fs::is_directory(request.directory, error)) {
        std::lock_guard<std::mutex> lock(mutex);
        result.reason = "directory_unavailable";
        result.error = "cannot use " + request.directory;
        return false;
    }
    fs::space_info space = fs::space(request.directory, error);
    if (!error && space.available < request.minFreeBytes) {
        std::lock_guard<std::mutex> lock(mutex);
        result.reason = "disk_full";
        result.error = "not enough free space";
        return false;
    }
    std::string name = uniqueStem(request.directory, fileTimestamp(start) + "_" + sanitizeName(request.label));
    auto created = createEncoder(request.format);
    std::string path = (fs::path(request.directory) / (name + "." + formatExtension(request.format))).string();
    if (!created || !created->open(path, rate, request.channels, request.options)) {
        std::lock_guard<std::mutex> lock(mutex);
        result.reason = "encoder_error";
        result.error = created ? created->error() : "format not available";
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex);
    stem = name;
    encoder = std::move(created);
    result.file = name + "." + formatExtension(request.format);
    result.path = path;
    return true;
}

void Recorder::run() {
    utils::setThreadName("rec-writer");
#ifdef __linux__
    // Below the receiver: encoding can wait, the buffer absorbs it.
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 5);
#endif
    std::string reason;
    bool failed = false;
    std::string failure;

    if (openFile(startTime)) {
        writeDocument("recording", "", false, true);

        std::vector<int16_t> chunk;
        using Clock = std::chrono::steady_clock;
        auto lastSync = Clock::now();
        auto lastDocument = lastSync;
        while (true) {
            size_t count = 0;
            bool done = false;
            uint64_t lost = 0;
            {
                std::unique_lock<std::mutex> lock(mutex);
                uint64_t end = stopping ? stopCount : writeCount;
                if (!stopping && end - readCount < (uint64_t)rate / 10) {
                    wake.wait_for(lock, std::chrono::milliseconds(200));
                    end = stopping ? stopCount : writeCount;
                }
                count = (size_t)std::min<uint64_t>(end - readCount, 4096);
                chunk.resize(count * 2);
                size_t copied = 0;
                while (copied < count) {
                    size_t at = (size_t)((readCount + copied) % capacity);
                    size_t part = std::min(count - copied, capacity - at);
                    std::memcpy(&chunk[copied * 2], &ring[at * 2], part * 2 * sizeof(int16_t));
                    copied += part;
                }
                readCount += count;
                done = stopping && readCount >= stopCount;
                if (stopping) { reason = stopReason; }
                lost = dropped - inherited;
            }

            if (count) {
                if (!encoder->write(chunk.data(), count)) {
                    failed = true;
                    reason = "write_error";
                    break;
                }
                for (int16_t sample : chunk) {
                    double value = sample / 32768.0;
                    squareSum += value * value;
                    peak = std::max(peak, std::abs(value));
                    clipped += sample >= 32767 || sample <= -32768;
                }
                std::lock_guard<std::mutex> lock(mutex);
                fileFrames += count;
                result.bytes = encoder->bytes();
            }
            if (done) { break; }

            if (lost > (uint64_t)rate * 2) {
                // Two seconds lost: this device cannot keep up with the format.
                reason = "overload";
                failed = true;
                failure = "the encoder could not keep up";
                addEvent("overload", { { "dropped_samples", lost } });
                break;
            }
            if (encoder->bytes() >= request.maxFileBytes) {
                reason = "size_limit";
                break;
            }
            auto now = Clock::now();
            if (now - lastSync >= std::chrono::seconds(2)) {
                lastSync = now;
                std::error_code error;
                fs::space_info space = fs::space(request.directory, error);
                if (error) {
                    failed = true;
                    reason = "directory_unavailable";
                    break;
                }
                if (space.available < request.minFreeBytes) {
                    reason = "disk_full";
                    break;
                }
                if (!encoder->sync()) {
                    failed = true;
                    reason = "write_error";
                    break;
                }
            }
            if (now - lastDocument >= std::chrono::seconds(10)) {
                lastDocument = now;
                if (!encoder->sync(true)) {
                    failed = true;
                    reason = "write_error";
                    break;
                }
                writeDocument("recording", "", false, true);
            }
        }

        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!stopping) {
                // Ended on its own: keep the capture side consistent.
                stopping = true;
                stopCount = readCount;
                carry = reason == "size_limit";
                tail = false;
                historyStart = carry ? readCount : writeCount;
            }
            else if (reason == "size_limit" && readCount < stopCount) {
                // Full before a requested stop was drained: the rest goes to
                // one more file.
                carry = tail = true;
                tailEnd = stopCount;
                tailReason = stopReason;
                historyStart = readCount;
            }
            finalizing = true;
            endTime = std::chrono::system_clock::now();
        }
        if (!encoder->close()) {
            failed = true;
            if (reason != "overload") { reason = "write_error"; }
        }
        if (failed && failure.empty()) { failure = encoder->error().empty() ? reason : encoder->error(); }
        if (reason == "disk_full" && failure.empty()) {
            std::lock_guard<std::mutex> lock(mutex);
            // Full with a stop already requested: what was still queued is lost.
            if (!carry && readCount < stopCount) { failure = "disk full: the end of the recording was not saved"; }
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            result.bytes = encoder->bytes();
        }
        std::string state = failed ? "incomplete" : "complete";
        json out = document(state, reason, !failed);
        std::string path = (fs::path(request.directory) / (stem + ".json")).string();
        bool saved = writeAtomic(path, out.dump(2, ' ', false, json::error_handler_t::replace) + "\n", true) &&
            appendIndex(request.directory, out);
        if (!saved && failure.empty()) { failure = "could not write the metadata"; }
        flog::info("Recorder: {0} closed ({1}), {2} bytes, {3} samples dropped", result.file, reason,
            (uint64_t)encoder->bytes(), (uint64_t)dropped);
    }

    std::lock_guard<std::mutex> lock(mutex);
    if (encoder) {
        result.reason = reason;
        result.error = failure;
    }
    else {
        flog::error("Recorder: {0}", result.error);
    }
    encoder.reset();
    recording = false;
    stopping = false;
    finalizing = false;
    ++result.finished;
}

}
