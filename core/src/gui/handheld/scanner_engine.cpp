#include "scanner_engine.h"
#include "bands.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace handheld {

namespace {

constexpr float MISSING = -std::numeric_limits<float>::infinity();
// The waterfall blanks the FFT with -1000 dB while it has no data.
constexpr float BLANK_DB = -900.0f;

int binIndex(const Spectrum& spectrum, double frequency) {
    return (int)std::floor((frequency - spectrum.startHz) / spectrum.binHz());
}

}

const char* scanPresetName(ScanPreset preset) {
    switch (preset) {
        case ScanPreset::FM: return "FM Broadcast";
        case ScanPreset::Shortwave: return "Shortwave AM";
        case ScanPreset::ShortwaveSSB: return "Shortwave SSB";
        case ScanPreset::Air: return "Airband";
        case ScanPreset::Marine: return "Marine VHF";
        case ScanPreset::Custom: return "Custom";
        default: return "Current band";
    }
}

std::vector<int> scanPresetBands(ScanPreset preset) {
    const char* group = scanPresetName(preset);
    if (preset == ScanPreset::Shortwave) { group = "Shortwave"; }
    if (preset == ScanPreset::ShortwaveSSB) { group = "Ham SSB"; }
    const auto& all = bands();
    std::vector<int> result;
    for (int index = 0; index < (int)all.size(); ++index) {
        const Band& band = all[index];
        if (band.group == group && (preset != ScanPreset::ShortwaveSSB || band.hf)) { result.push_back(index); }
    }
    std::sort(result.begin(), result.end(), [&](int a, int b) { return all[a].minHz < all[b].minHz; });
    return result;
}

std::vector<int> scanRoute(std::vector<int> ranges, double fromHz, int direction) {
    const auto& all = bands();
    if (direction < 0) { std::reverse(ranges.begin(), ranges.end()); }
    auto first = std::find_if(ranges.begin(), ranges.end(), [&](int band) {
        return direction > 0 ? fromHz <= all[band].maxHz : fromHz >= all[band].minHz;
    });
    if (first != ranges.end()) { std::rotate(ranges.begin(), first, ranges.end()); }
    return ranges;
}

float noiseFloor(const Spectrum& spectrum, double fromHz, double toHz) {
    if (!spectrum.valid()) { return MISSING; }
    int low = std::clamp(binIndex(spectrum, std::min(fromHz, toHz)), 0, spectrum.count - 1);
    int high = std::clamp(binIndex(spectrum, std::max(fromHz, toHz)), 0, spectrum.count - 1);
    std::vector<float> bins(spectrum.levels + low, spectrum.levels + high + 1);
    auto quarter = bins.begin() + bins.size() / 4;
    std::nth_element(bins.begin(), quarter, bins.end());
    return *quarter;
}

double occupiedScanBandwidth(const Spectrum& spectrum, double frequencyHz, double bandwidthHz) {
    if (!spectrum.valid() || bandwidthHz < 6.0 * spectrum.binHz()) { return 0.0; }
    double half = bandwidthHz / 2.0;
    if (frequencyHz - bandwidthHz < spectrum.startHz || frequencyHz + bandwidthHz >= spectrum.endHz()) { return 0.0; }
    float noise = std::min(noiseFloor(spectrum, frequencyHz - bandwidthHz, frequencyHz - half),
        noiseFloor(spectrum, frequencyHz + half, frequencyHz + bandwidthHz));
    float peak = channelLevel(spectrum, frequencyHz, bandwidthHz);
    if (noise <= BLANK_DB || peak - noise < 10.0f) { return 0.0; }
    float threshold = std::max(noise + 6.0f, peak - 30.0f);
    int first = binIndex(spectrum, frequencyHz - half);
    int last = binIndex(spectrum, frequencyHz + half);
    double radius = 0.0;
    for (int i = first; i <= last; ++i) {
        if (spectrum.levels[i] < threshold) { continue; }
        double binCenter = spectrum.startHz + (i + 0.5) * spectrum.binHz();
        radius = std::max(radius, std::abs(binCenter - frequencyHz));
    }
    // Include guard bins so the suggested passband leaves room for fading
    // sidebands and for a carrier between FFT bins.
    return 2.0 * (radius + 2.0 * spectrum.binHz());
}

float channelLevel(const Spectrum& spectrum, double frequencyHz, double widthHz) {
    if (!spectrum.valid()) { return MISSING; }
    double low = frequencyHz - widthHz * 0.5;
    double high = frequencyHz + widthHz * 0.5;
    if (high < spectrum.startHz || low >= spectrum.endHz()) { return MISSING; }
    int first = std::clamp(binIndex(spectrum, low), 0, spectrum.count - 1);
    int last = std::clamp(binIndex(spectrum, high), 0, spectrum.count - 1);
    float best = MISSING;
    for (int i = first; i <= last; ++i) { best = std::max(best, spectrum.levels[i]); }
    return best;
}

std::vector<Detection> detectStations(const Spectrum& spectrum, const ChannelGrid& grid,
    double measureWidthHz, float noiseDb, float thresholdDb,
    double fromHz, double toHz, double dcGuardHz) {
    std::vector<Detection> stations;
    double step = grid.stepHz;
    if (!spectrum.valid() || step <= 0.0 || noiseDb <= BLANK_DB) { return stations; }
    double tolerance = step * 1e-3;
    double low = std::max(std::min(fromHz, toHz), grid.minHz);
    double high = std::min(std::max(fromHz, toHz), grid.maxHz);

    // A channel next to the DC spike must not lose against it.
    auto level = [&](double frequency) {
        if (std::abs(frequency - spectrum.centerHz) < dcGuardHz) { return MISSING; }
        return channelLevel(spectrum, frequency, measureWidthHz);
    };
    for (double frequency = stepFrequency(low - tolerance, step, grid.offsetHz, 1);
        frequency <= high + tolerance; frequency += step) {
        float here = level(frequency);
        if (here <= BLANK_DB || here - noiseDb < thresholdDb) { continue; }
        // Strictly above the lower neighbour, so a flat top counts once.
        if (here > level(frequency - step) && here >= level(frequency + step)) {
            stations.push_back({ frequency, here - noiseDb });
        }
    }

    // The level decides on the coarse line; for steps narrower than a few of its
    // points (AM shortwave, SSB, CW) the full one says which channel it is.
    if (spectrum.fine && spectrum.fineCount > spectrum.count && step < 4.0 * spectrum.binHz()) {
        double fineHz = spectrum.spanHz / spectrum.fineCount;
        double reach = measureWidthHz * 0.5 + spectrum.binHz();
        for (Detection& station : stations) {
            int first = std::max(0, (int)std::floor((station.frequencyHz - reach - spectrum.startHz) / fineHz));
            int last = std::min(spectrum.fineCount - 1, (int)std::floor((station.frequencyHz + reach - spectrum.startHz) / fineHz));
            float best = MISSING;
            double peak = station.frequencyHz;
            for (int i = first; i <= last; ++i) {
                double frequency = spectrum.startHz + (i + 0.5) * fineHz;
                if (std::abs(frequency - spectrum.centerHz) < dcGuardHz || spectrum.fine[i] <= best) { continue; }
                best = spectrum.fine[i];
                peak = frequency;
            }
            double channel = stepFrequency(peak - step * 0.5, step, grid.offsetHz, 1);
            if (channel >= low - tolerance && channel <= high + tolerance) { station.frequencyHz = channel; }
        }
        // Neighbouring channels may have led to the same peak.
        stations.erase(std::unique(stations.begin(), stations.end(), [&](const Detection& a, const Detection& b) {
            return std::abs(a.frequencyHz - b.frequencyHz) < step * 0.5;
        }), stations.end());
    }
    return stations;
}

void ScanEngine::begin(Task task, const ScanSettings& settings, double fromHz, int travel, double now) {
    config = settings;
    config.grid.stepHz = std::max(1.0, config.grid.stepHz);
    currentTask = task;
    direction = travel >= 0 ? 1 : -1;
    origin = fromHz;
    cursor = fromHz;
    // Outside the grid, start from its near end.
    if (!inGrid(cursor)) { cursor = direction > 0 ? config.grid.minHz - config.grid.stepHz * 0.5 : config.grid.maxHz + config.grid.stepHz * 0.5; }
    travelled = 0.0;
    settleUntil = now;
    placed = false;
    stalls = 0;
    retuneTarget = 0.0;
    parked = false;
    paused = false;
    noise = std::numeric_limits<float>::infinity();
    results.clear();
}

void ScanEngine::seek(const ScanSettings& settings, double fromHz, int travel, double now) {
    begin(Task::Seek, settings, fromHz, travel, now);
}

void ScanEngine::scan(const ScanSettings& settings, double fromHz, double now) {
    begin(Task::Scan, settings, fromHz, 1, now);
}

void ScanEngine::sweep(const ScanSettings& settings, double fromHz, double now) {
    begin(Task::Sweep, settings, fromHz, 1, now);
    cursor = config.grid.minHz - config.grid.stepHz * 0.5;
}

void ScanEngine::stop() {
    currentTask = Task::Idle;
    parked = false;
    paused = false;
}

void ScanEngine::resume() {
    paused = false;
    if (parked) {
        // Leave the station now; waiting for it to fade would stop here again.
        parked = false;
        cursor = parkedAt;
        placed = false;
    }
}

float ScanEngine::progress() const {
    const ChannelGrid& grid = config.grid;
    if (currentTask != Task::Sweep || grid.maxHz <= grid.minHz) { return 0.0f; }
    return (float)std::clamp((cursor - grid.minHz) / (grid.maxHz - grid.minHz), 0.0, 1.0);
}

bool ScanEngine::inGrid(double frequency) const {
    double tolerance = config.grid.stepHz * 1e-3;
    return frequency >= config.grid.minHz - tolerance && frequency <= config.grid.maxHz + tolerance;
}

double ScanEngine::measureWidth(const Spectrum& spectrum) const {
    // Narrower than a channel, so neighbours are measured apart.
    return std::max(std::min(config.grid.stepHz, config.channelWidthHz) * 0.5, 2.0 * spectrum.binHz());
}

void ScanEngine::trackNoise(float windowNoise) {
    // A narrow window can be filled by one station (FM with a low sample
    // rate), so remember the quietest window. Rising slowly still follows
    // gain changes during a long scan.
    noise = std::min(windowNoise, noise + NOISE_RISE_DB);
}

ScanEngine::Step ScanEngine::update(double now, const Spectrum& spectrum) {
    if (currentTask == Task::Idle || now < settleUntil || !spectrum.valid()) { return {}; }
    if (paused && !parked) { return {}; }

    if (parked) {
        if (paused) { return {}; }
        double margin = spectrum.spanHz * EDGE_MARGIN;
        trackNoise(noiseFloor(spectrum, spectrum.startHz + margin, spectrum.endHz() - margin));
        float level = channelLevel(spectrum, parkedAt, measureWidth(spectrum));
        // A little hysteresis, so a fading station is not left too early.
        if (level - noise >= config.thresholdDb - 3.0f) {
            lastSignal = now;
            return {};
        }
        if (now - lastSignal < config.lingerSeconds) { return {}; }
        parked = false;
        cursor = parkedAt;
        placed = false;
    }
    return examineWindow(now, spectrum);
}

ScanEngine::Step ScanEngine::examineWindow(double now, const Spectrum& spectrum) {
    const ChannelGrid& grid = config.grid;
    double step = grid.stepHz;
    double span = grid.maxHz - grid.minHz;

    if (travelled > span + step) {
        if (currentTask == Task::Seek) { return finish(Event::NotFound, origin); }
        travelled = 0.0; // Scan: another lap
    }
    double first = stepFrequency(cursor, step, grid.offsetHz, direction);
    if (!inGrid(first)) {
        if (currentTask == Task::Sweep) { return finish(Event::SweepDone, origin); }
        if (!config.wrap) {
            Step end = finish(Event::EndOfRange, origin);
            end.command = {};
            return end;
        }
        cursor = direction > 0 ? grid.minHz - step * 0.5 : grid.maxHz + step * 0.5;
        first = stepFrequency(cursor, step, grid.offsetHz, direction);
        if (!inGrid(first)) { return finish(Event::NotFound, origin); }
    }

    double margin = spectrum.spanHz * EDGE_MARGIN;
    double low = spectrum.startHz + margin;
    double high = spectrum.endHz() - margin;
    if (first < low || first > high) { return retune(now, spectrum, first); }
    stalls = 0;

    double width = measureWidth(spectrum);
    double guard = width * 0.5 + spectrum.binHz();
    double limit = direction > 0 ? std::min(high, grid.maxHz) : std::max(low, grid.minHz);
    if (!placed) {
        // This window is centred wherever the user left it: stop before the
        // channel on the DC spike and examine it in a window of our own.
        double dc = grid.offsetHz + std::round((spectrum.centerHz - grid.offsetHz) / step) * step;
        bool ahead = (dc - first) * direction >= -step * 1e-3 && (limit - dc) * direction >= 0.0;
        if (ahead && std::abs(dc - spectrum.centerHz) < guard) { limit = dc - direction * step * 0.5; }
    }

    if ((limit - first) * direction >= -step * 1e-3) {
        trackNoise(noiseFloor(spectrum, low, high));
        std::vector<Detection> stations = detectStations(spectrum, grid, width, noise, config.thresholdDb,
            first, limit, placed ? guard : 0.0);
        if (currentTask == Task::Sweep) {
            results.insert(results.end(), stations.begin(), stations.end());
        }
        else if (!stations.empty()) {
            Detection station = direction > 0 ? stations.front() : stations.back();
            travelled += std::abs(station.frequencyHz - cursor);
            cursor = station.frequencyHz;
            Step result = tuneChannel(now, station.frequencyHz);
            result.event = Event::Found;
            if (currentTask == Task::Seek) { currentTask = Task::Idle; }
            else {
                parked = true;
                parkedAt = station.frequencyHz;
                lastSignal = now;
            }
            return result;
        }
    }

    travelled += std::max(0.0, (limit - cursor) * direction);
    cursor = limit;
    first = stepFrequency(cursor, step, grid.offsetHz, direction);
    // Off the end of the grid: the next update wraps or finishes.
    if (!inGrid(first)) { return {}; }
    return retune(now, spectrum, first);
}

ScanEngine::Step ScanEngine::retune(double now, const Spectrum& spectrum, double firstChannel) {
    // A retune that does not move the window (receiver stopped, tuner at its
    // limit) would repeat forever.
    stalls = (placed && firstChannel == retuneTarget) ? stalls + 1 : 0;
    if (stalls > 3) { return finish(currentTask == Task::Sweep ? Event::SweepDone : Event::NotFound, origin); }
    retuneTarget = firstChannel;

    // Put the first unexamined channel just inside the usable part of the
    // window and the centre (DC spike) half-way between two channels.
    double step = config.grid.stepHz;
    double usableHalf = spectrum.spanHz * (0.5 - EDGE_MARGIN);
    double measureHalf = measureWidth(spectrum) * 0.5;
    double reach = usableHalf - measureHalf;
    double channels = std::floor(reach / step - 0.5);
    // Windows narrower than two channels hold one channel, clear of the DC
    // guard (measureHalf + one bin).
    double single = std::max(reach, std::min(usableHalf - spectrum.binHz(), measureHalf + 2.0 * spectrum.binHz()));
    double center = firstChannel + direction * (channels >= 0.0 ? (channels + 0.5) * step : single);
    placed = true;
    settleUntil = now + config.settleSeconds;
    Step result;
    result.command = { Command::Kind::TuneCenter, center };
    return result;
}

ScanEngine::Step ScanEngine::tuneChannel(double now, double frequency) {
    // Tuning the VFO can move the window.
    placed = false;
    settleUntil = now + config.settleSeconds;
    Step result;
    result.command = { Command::Kind::TuneChannel, frequency };
    return result;
}

ScanEngine::Step ScanEngine::finish(Event event, double frequency) {
    currentTask = Task::Idle;
    parked = false;
    paused = false;
    Step result;
    result.command = { Command::Kind::TuneChannel, frequency };
    result.event = event;
    return result;
}

}
