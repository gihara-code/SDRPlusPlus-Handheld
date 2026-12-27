#pragma once

#include "encoder.h"
#include "metadata.h"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

// Recording session: a bounded buffer of demodulated audio filled by the
// capture thread, and a writer thread that encodes it and keeps the sidecar
// JSON up to date. The same buffer holds the pre-recording history, so the
// file starts exactly where the history does: nothing lost or repeated.
// The capture side never blocks on the disk; when the writer cannot keep up,
// audio is dropped from the recording, never from the receiver.

namespace recording {

struct StartRequest {
    std::string directory;
    Format format = Format::WAV;
    EncoderOptions options;
    int channels = 2;
    // Name after the timestamp, e.g. "99.700MHz_WFM_STATION".
    std::string label = "audio";
    // Same for every file of one listening session.
    std::string sessionId;
    int part = 1;
    // Sidecar sections provided by the program (rf, signal, station...).
    nlohmann::json context = nlohmann::json::object();
    // Stop rather than fill the medium, or grow a file past what FAT allows.
    uint64_t minFreeBytes = 64ull << 20;
    uint64_t maxFileBytes = 2000000000ull;
};

struct Status {
    enum class State { Idle, Recording, Finalizing };
    State state = State::Idle;
    double seconds = 0.0; // audio in the current or last file
    uint64_t bytes = 0;
    uint64_t droppedFrames = 0;
    std::string file;     // name of the current or last audio file
    std::string path;     // full path of it
    std::string sessionId;
    int part = 1;
    // Why the last file ended ("user", "disk_full"...) and, on failure, what
    // went wrong. Valid once state is Idle again.
    std::string reason;
    std::string error;
    // Grows with every finished file, failed or not.
    unsigned int finished = 0;
};

class Recorder {
public:
    Recorder() = default;
    Recorder(const Recorder&) = delete;
    ~Recorder() { shutdown(); }

    // Allocates the buffer for this rate, keeping prerollSeconds of history.
    // Fails while recording. A new rate or length discards the history.
    bool configure(int sampleRate, int prerollSeconds);
    // Frees the buffer (nothing to record or remember). Fails while recording.
    bool release();
    int sampleRate() const;
    int prerollSeconds() const;
    bool allocated() const;

    // Level applied to what is captured from now on, in dB (0 = unchanged).
    // Negative values keep headroom for audio that peaks above full scale.
    void setGain(float db);
    // Capture thread: interleaved stereo frames in -1..1, at blockRate (0: the
    // configured one). A block at another rate ends the current file there
    // ("format_change") and is held until the buffer is configured for it.
    void push(const float* stereo, size_t frames, int blockRate = 0);
    // Rate the next file must be configured with: the one of the audio still to
    // be written.
    int nextSampleRate() const;
    // The last block said its rate.
    bool ratesTagged() const;
    // The history no longer belongs to what is being received. Ignored while a
    // split is in progress: that audio belongs to the running session.
    void discardPreroll();
    // A stop() arrived while a full file was being closed: the audio up to it
    // is still owed to one more file, which start() ends at that point.
    bool tailPending() const;
    // No next file follows the split: its audio is just history again.
    void abandonSplit();
    // History available to the next recording, and all frames ever pushed.
    double prerollAvailable() const;
    uint64_t capturedFrames() const;

    // False (with the reason in status().error) if it cannot start.
    bool start(const StartRequest& request);
    // Asynchronous: the writer drains what was captured and closes the file.
    void stop(const std::string& reason);
    // stop() and wait for the file to be closed.
    void shutdown(const std::string& reason = "shutdown");

    Status status() const;
    bool active() const;
    // Replaces the program's sidecar sections; written with the next update.
    void updateContext(const nlohmann::json& context);
    // Stamped with UTC time and the position in the audio file.
    void addEvent(const std::string& type, const nlohmann::json& details = nlohmann::json::object());

    static constexpr int HEADROOM_SECONDS = 8;
    static constexpr int MAX_EVENTS = 500;

private:
    void run();
    bool openFile(TimePoint start);
    void convert(int16_t* out, const float* in, size_t samples) const; // needs mutex
    void dropPending();                                                // needs mutex
    nlohmann::json document(const std::string& state, const std::string& reason, bool finalized);
    bool writeDocument(const std::string& state, const std::string& reason, bool finalized, bool durable);
    void appendEvent(const std::string& type, const nlohmann::json& details);
    double positionSeconds() const; // needs mutex

    mutable std::mutex mutex;
    std::condition_variable wake;
    std::vector<int16_t> ring; // interleaved stereo
    size_t capacity = 0;       // frames
    int rate = 0;
    int preroll = 0;           // seconds
    float gainDb = 0.0f;
    float gainScale = 32767.0f; // full scale times the capture gain
    float fileGainDb = 0.0f;    // gain when the current file started
    uint64_t writeCount = 0;   // frames pushed
    uint64_t readCount = 0;    // frames taken by the writer
    uint64_t historyStart = 0; // oldest frame the next file may include
    uint64_t fileStart = 0;    // first frame of the current file
    uint64_t stopCount = 0;    // last frame + 1, once stopping
    uint64_t dropped = 0;
    // The last file was split: the next one starts where it ended.
    bool carry = false;
    bool tail = false;         // stop() asked for while splitting
    uint64_t tailEnd = 0;
    std::string tailReason;
    uint64_t carryDropped = 0; // lost while splitting, owed to the next file
    uint64_t inherited = 0;    // of dropped, those lost before this file
    // Audio already at a new rate, waiting for the buffer to be rebuilt.
    std::vector<int16_t> pending;
    int pendingRate = 0;
    bool pendingSession = false; // belongs to the recording being made
    bool pendingTail = false;    // stop() asked for while waiting
    size_t pendingTailFrames = 0;
    std::string pendingReason;
    bool tagged = false;
    bool recording = false;    // the writer owns [readCount, writeCount)
    bool stopping = false;
    bool finalizing = false;
    std::string stopReason;

    std::thread writer;
    std::mutex controlMutex; // start/stop/configure from the program

    // Current file; written by the writer thread after start().
    StartRequest request;
    std::unique_ptr<AudioEncoder> encoder;
    std::string stem;
    std::string recordingId;
    TimePoint startTime;
    TimePoint endTime;
    uint64_t prerollFrames = 0;
    uint64_t fileFrames = 0;
    double peak = 0.0;
    double squareSum = 0.0;
    uint64_t clipped = 0;
    nlohmann::json events = nlohmann::json::array();
    bool eventsTruncated = false;
    Status result;
};

}
