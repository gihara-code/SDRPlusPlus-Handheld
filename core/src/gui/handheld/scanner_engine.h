#pragma once

#include <stdint.h>
#include <vector>

// Station detection on the waterfall's FFT, kept free of GUI and DSP code so
// it can be unit tested (ports/x55/test_scanner.cpp). The approach follows
// misc_modules/scanner: look at every channel visible in the current FFT
// window and retune only when the window holds nothing more to examine.

namespace handheld {

enum class ScanPreset { CurrentBand, FM, Shortwave, ShortwaveSSB, Air, Marine, Custom, Count };

const char* scanPresetName(ScanPreset preset);
// Indices into bands(), in frequency order. CurrentBand and Custom are
// resolved by the caller using the receiver state and the saved range.
std::vector<int> scanPresetBands(ScanPreset preset);

// The latest FFT line as shown by the waterfall: `count` levels in dB spread
// evenly over [startHz, startHz + spanHz). centerHz is the tuner frequency,
// where RTL-SDR dongles show a DC spike.
struct Spectrum {
    const float* levels = nullptr;
    int count = 0;
    double startHz = 0.0;
    double spanHz = 0.0;
    double centerHz = 0.0;

    double binHz() const { return spanHz / count; }
    double endHz() const { return startHz + spanHz; }
    bool valid() const { return levels && count > 8 && spanHz > 0.0; }
};

// Which FFT lines a scan decision may use. After the window moves (retune or
// zoom) the line already queued and the one whose samples were being captured
// still show the old place, so both are skipped; no line is used twice.
class FrameGate {
public:
    static constexpr int STALE_LINES = 2;

    // serial: lines produced so far.
    bool accept(uint64_t serial, double centerHz, double startHz, double spanHz, int count) {
        if (centerHz != center || startHz != start || spanHz != span || count != width) {
            center = centerHz;
            start = startHz;
            span = spanHz;
            width = count;
            first = serial + STALE_LINES + 1;
        }
        if (serial < first || serial == used) { return false; }
        used = serial;
        return true;
    }

private:
    double center = 0.0, start = 0.0, span = 0.0;
    int width = 0;
    uint64_t first = 0, used = 0;
};

// Channels sit at offsetHz + n * stepHz, from minHz to maxHz.
struct ChannelGrid {
    double minHz = 0.0;
    double maxHz = 0.0;
    double stepHz = 1.0;
    double offsetHz = 0.0;
};

struct Detection {
    double frequencyHz;
    float snrDb; // above the noise floor
};

// Estimate occupied bandwidth around the tuned frequency, using the same
// spectrum as the scanner. Zero means there is too little evidence to narrow.
double occupiedScanBandwidth(const Spectrum& spectrum, double frequencyHz, double bandwidthHz);

// Level that a quarter of the bins between fromHz and toHz stay below. A
// low percentile rather than the median keeps the estimate on the noise even
// when stations cover most of the window (FM in a city).
float noiseFloor(const Spectrum& spectrum, double fromHz, double toHz);

// Strongest bin within widthHz around frequencyHz, -inf outside the spectrum.
float channelLevel(const Spectrum& spectrum, double frequencyHz, double widthHz);

// Grid channels between fromHz and toHz (inclusive) that stand thresholdDb
// above the noise and are the strongest among their grid neighbours: a
// strong station also lifts the channels next to it. Channels closer than
// dcGuardHz to the spectrum centre are ignored. Sorted by frequency.
std::vector<Detection> detectStations(const Spectrum& spectrum, const ChannelGrid& grid,
    double measureWidthHz, float noiseDb, float thresholdDb,
    double fromHz, double toHz, double dcGuardHz);

struct ScanSettings {
    ChannelGrid grid;
    double channelWidthHz = 10000.0; // demodulator bandwidth
    float thresholdDb = 10.0f;       // above the noise floor
    double settleSeconds = 0.25;     // after a retune, before the FFT is trusted
    double lingerSeconds = 2.0;      // Scan: stay this long after a signal drops
};

// Background scanning state machine. The caller feeds it the latest FFT
// every frame and executes the command it returns; the engine never touches
// the receiver itself.
class ScanEngine {
public:
    enum class Task { Idle, Seek, Scan, Sweep };

    struct Command {
        enum class Kind { None, TuneCenter, TuneChannel };
        Kind kind = Kind::None;
        double frequencyHz = 0.0;
    };

    enum class Event {
        None,
        Found,     // Seek or Scan stopped on a station (the command tunes it)
        NotFound,  // Seek went round the whole range (the command tunes back)
        SweepDone, // results in found() (the command tunes back)
    };

    struct Step {
        Command command;
        Event event = Event::None;
    };

    // Next station from fromHz in direction (+1 up, -1 down), wrapping at the
    // ends of the grid.
    void seek(const ScanSettings& settings, double fromHz, int direction, double now);
    // Seek upwards forever, staying on each station while it transmits.
    void scan(const ScanSettings& settings, double fromHz, double now);
    // Visit the whole grid once and collect every station.
    void sweep(const ScanSettings& settings, double fromHz, double now);
    void stop();
    // Scan: freeze on the current frequency until resume(), which then moves
    // on to the next station at once.
    void pause() { paused = true; }
    void resume();

    Step update(double now, const Spectrum& spectrum);

    Task task() const { return currentTask; }
    bool running() const { return currentTask != Task::Idle; }
    // Scan is parked on a station.
    bool holding() const { return parked; }
    bool isPaused() const { return paused; }
    // Sweep: fraction of the grid visited.
    float progress() const;
    const std::vector<Detection>& found() const { return results; }
    const ScanSettings& settings() const { return config; }
    // Frequency the current or last task started from.
    double startFrequency() const { return origin; }

    // Width of the FFT window, measured in from each edge, that is not used
    // for detection: the tuner's anti-alias filter rolls off there.
    static constexpr double EDGE_MARGIN = 0.1;

private:
    void begin(Task task, const ScanSettings& settings, double fromHz, int direction, double now);
    double measureWidth(const Spectrum& spectrum) const;
    Step examineWindow(double now, const Spectrum& spectrum);
    Step retune(double now, const Spectrum& spectrum, double firstChannel);
    Step finish(Event event, double frequency);
    Step tuneChannel(double now, double frequency);
    bool inGrid(double frequency) const;
    void trackNoise(float windowNoise);
    static constexpr float NOISE_RISE_DB = 1.0f;

    ScanSettings config;
    Task currentTask = Task::Idle;
    int direction = 1;
    // Everything between the start and the cursor has been examined.
    double cursor = 0.0;
    double travelled = 0.0;
    double origin = 0.0;
    double settleUntil = 0.0;
    // The engine chose the current window, so its DC spike falls between
    // channels; otherwise the channel at the centre is examined in a new one.
    bool placed = false;
    int stalls = 0;
    double retuneTarget = 0.0;
    bool parked = false;
    bool paused = false;
    double parkedAt = 0.0;
    double lastSignal = 0.0;
    float noise = 0.0f;
    std::vector<Detection> results;
};

}
