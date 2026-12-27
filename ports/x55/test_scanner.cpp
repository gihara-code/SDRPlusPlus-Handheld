#include <gui/handheld/bands.h>
#include <gui/handheld/scanner_engine.h>
#include <gui/widgets/scan_bins.h>
#include <interfaces/radio.h>
#include <dsp/buffer/spectrum_framer.h>
#include <dsp/spectrum_frame.h>
#include <signal_path/fft_plan.h>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

using handheld::ChannelGrid;
using handheld::Detection;
using handheld::ScanEngine;
using handheld::ScanSettings;
using handheld::Spectrum;

namespace {

struct Station {
    double frequency;
    float level;     // dB at the carrier
    double halfWidth; // occupied bandwidth / 2
    bool on = true;
};

// A receiver with an RTL-SDR-like FFT: noise with ripple, a DC spike at the
// tuner frequency, and stations with a rounded top. Commands from the engine
// retune it the way the waterfall and tuner do.
struct Receiver {
    std::vector<Station> stations;
    double center = 100e6;
    double vfo = 100e6;
    double span = 2.4e6;
    int bins = 1024;
    bool dcSpike = true;
    std::vector<float> levels;
    double now = 0.0;
    int retunes = 0;

    float world(double frequency) const {
        // Deterministic +-1.5 dB ripple.
        unsigned hash = (unsigned)(long long)std::llround(frequency / 97.0) * 2654435761u;
        float level = -100.0f + ((hash >> 16) % 300) / 100.0f - 1.5f;
        for (const Station& station : stations) {
            double distance = std::abs(frequency - station.frequency) / station.halfWidth;
            if (station.on && distance < 1.0) { level = std::max(level, station.level - 6.0f * (float)(distance * distance)); }
        }
        return level;
    }

    Spectrum spectrum() {
        levels.resize(bins);
        double start = center - span / 2.0;
        double bin = span / bins;
        for (int i = 0; i < bins; ++i) { levels[i] = world(start + (i + 0.5) * bin); }
        if (dcSpike) { levels[(int)((center - start) / bin)] = -60.0f; }
        Spectrum result;
        result.levels = levels.data();
        result.count = bins;
        result.startHz = start;
        result.spanHz = span;
        result.centerHz = center;
        return result;
    }

    void execute(const ScanEngine::Command& command) {
        if (command.kind == ScanEngine::Command::Kind::TuneCenter) {
            center = vfo = command.frequencyHz;
            ++retunes;
        }
        else if (command.kind == ScanEngine::Command::Kind::TuneChannel) {
            vfo = command.frequencyHz;
            // Like normal tuning: the view follows only when the VFO leaves it.
            if (std::abs(vfo - center) > span * 0.4) { center = vfo + span * 0.25; }
        }
    }

    // Runs the engine at 15 FFT frames per second until it reports an event.
    ScanEngine::Event run(ScanEngine& engine, double seconds = 600.0) {
        for (double end = now + seconds; now < end; now += 1.0 / 15.0) {
            ScanEngine::Step step = engine.update(now, spectrum());
            execute(step.command);
            if (step.event != ScanEngine::Event::None) { return step.event; }
        }
        return ScanEngine::Event::None;
    }
};

ScanSettings settingsFor(const char* band) {
    const handheld::Band& info = handheld::bands()[handheld::findBand(band)];
    ScanSettings settings;
    settings.grid = { info.minHz, info.maxHz, (double)info.stepHz, (double)info.gridOffsetHz };
    settings.channelWidthHz = info.bandwidthHz;
    settings.thresholdDb = 10.0f;
    settings.settleSeconds = 0.25;
    settings.lingerSeconds = 2.0;
    return settings;
}

bool near(double a, double b) { return std::abs(a - b) < 1.0; }

std::vector<double> frequencies(const std::vector<Detection>& found) {
    std::vector<double> result;
    for (const Detection& station : found) { result.push_back(station.frequencyHz); }
    return result;
}

void testDetection() {
    Receiver rx;
    rx.center = 100e6;
    rx.dcSpike = false;
    // A strong station lifts its neighbours; only its own channel counts.
    rx.stations = { { 100.1e6, -40.0f, 150e3 }, { 99.5e6, -88.0f, 80e3 }, { 99.3e6, -95.0f, 80e3 } };
    Spectrum spectrum = rx.spectrum();
    float noise = handheld::noiseFloor(spectrum, spectrum.startHz, spectrum.endHz());
    assert(noise > -101.5f && noise < -98.0f);
    assert(std::isinf(handheld::channelLevel(spectrum, 50e6, 100e3)));

    ChannelGrid fm = settingsFor("FM").grid;
    std::vector<Detection> found = handheld::detectStations(spectrum, fm, 100e3, noise, 10.0f, 99.0e6, 101.0e6, 0.0);
    assert(found.size() == 2);
    assert(near(found[0].frequencyHz, 99.5e6) && near(found[1].frequencyHz, 100.1e6));
    assert(found[1].snrDb > 55.0f);

    // The range is inclusive and clipped to the grid.
    found = handheld::detectStations(spectrum, fm, 100e3, noise, 10.0f, 100.1e6, 100.1e6, 0.0);
    assert(found.size() == 1);
    // A guarded channel on the DC spike is never reported.
    rx.dcSpike = true;
    rx.center = 99.7e6;
    spectrum = rx.spectrum();
    found = handheld::detectStations(spectrum, fm, 100e3, noise, 10.0f, 99.6e6, 99.8e6, 52e3);
    assert(found.empty());
}

void testSeek() {
    Receiver rx;
    rx.stations = { { 89.1e6, -50.0f, 90e3 }, { 95.3e6, -60.0f, 90e3 }, { 107.9e6, -70.0f, 90e3 } };
    ScanSettings fm = settingsFor("FM");
    ScanEngine engine;

    rx.center = rx.vfo = 88.1e6;
    engine.seek(fm, rx.vfo, 1, rx.now);
    assert(rx.run(engine) == ScanEngine::Event::Found && near(rx.vfo, 89.1e6));
    assert(!engine.running());

    // Several windows away.
    engine.seek(fm, rx.vfo, 1, rx.now);
    assert(rx.run(engine) == ScanEngine::Event::Found && near(rx.vfo, 95.3e6));
    engine.seek(fm, rx.vfo, -1, rx.now);
    assert(rx.run(engine) == ScanEngine::Event::Found && near(rx.vfo, 89.1e6));

    // Wraps at the ends of the band, both ways.
    rx.center = rx.vfo = 107.9e6;
    engine.seek(fm, rx.vfo, 1, rx.now);
    assert(rx.run(engine) == ScanEngine::Event::Found && near(rx.vfo, 89.1e6));
    engine.seek(fm, rx.vfo, -1, rx.now);
    assert(rx.run(engine) == ScanEngine::Event::Found && near(rx.vfo, 107.9e6));

    // The DC spike of a window left on a channel is not a station...
    rx.stations = { { 89.1e6, -50.0f, 90e3 }, { 95.3e6, -60.0f, 90e3 } };
    rx.center = rx.vfo = 90.1e6;
    engine.seek(fm, 89.5e6, 1, rx.now);
    assert(rx.run(engine) == ScanEngine::Event::Found && near(rx.vfo, 95.3e6));
    // ...but a real station there is still found, in a window of its own.
    rx.stations.push_back({ 92.1e6, -60.0f, 90e3 });
    rx.center = rx.vfo = 92.1e6;
    engine.seek(fm, 91.5e6, 1, rx.now);
    assert(rx.run(engine) == ScanEngine::Event::Found && near(rx.vfo, 92.1e6));

    // Nothing on the band: one lap, then back to where it started.
    rx.stations.clear();
    rx.center = rx.vfo = 100.1e6;
    engine.seek(fm, rx.vfo, 1, rx.now);
    assert(rx.run(engine) == ScanEngine::Event::NotFound && near(rx.vfo, 100.1e6));
    assert(!engine.running());

    // Outside the band the seek starts from its near end.
    rx.stations = { { 76.1e6, -50.0f, 90e3 } };
    rx.center = rx.vfo = 70e6;
    engine.seek(fm, rx.vfo, 1, rx.now);
    assert(rx.run(engine) == ScanEngine::Event::Found && near(rx.vfo, 76.1e6));
}

void testSweep() {
    Receiver rx;
    // Stations 400 kHz apart, a weak station just above the threshold, one
    // below it, and stations at both ends of the band.
    rx.stations = {
        { 76.1e6, -70.0f, 90e3 }, { 88.5e6, -45.0f, 120e3 }, { 88.9e6, -65.0f, 90e3 },
        { 94.7e6, -87.0f, 80e3 }, { 99.9e6, -94.0f, 80e3 }, { 101.1e6, -35.0f, 150e3 },
        { 107.9e6, -60.0f, 90e3 },
    };
    std::vector<double> expected = { 76.1e6, 88.5e6, 88.9e6, 94.7e6, 101.1e6, 107.9e6 };
    ScanSettings fm = settingsFor("FM");

    for (double span : { 2.4e6, 1.024e6, 500e3, 250e3 }) {
        ScanEngine engine;
        rx.span = span;
        rx.center = rx.vfo = 97.5e6;
        engine.sweep(fm, rx.vfo, rx.now);
        assert(engine.progress() == 0.0f);
        assert(rx.run(engine, 3600.0) == ScanEngine::Event::SweepDone);
        std::vector<double> found = frequencies(engine.found());
        assert(found.size() == expected.size());
        for (size_t i = 0; i < found.size(); ++i) { assert(near(found[i], expected[i])); }
        // Back where the sweep started.
        assert(near(rx.vfo, 97.5e6));
        assert(!engine.running());
    }

    // Shortwave: 5 kHz raster, AM stations 7 kHz wide.
    rx.span = 2.4e6;
    rx.stations = { { 5960e3, -50.0f, 3.5e3 }, { 5990e3, -70.0f, 3.5e3 }, { 6070e3, -80.0f, 3.5e3 } };
    ScanEngine engine;
    engine.sweep(settingsFor("SW 49 m"), 6000e3, rx.now);
    assert(rx.run(engine) == ScanEngine::Event::SweepDone);
    std::vector<double> found = frequencies(engine.found());
    assert(found.size() == 3 && near(found[0], 5960e3) && near(found[1], 5990e3) && near(found[2], 6070e3));

    // PX channels sit on 26.965, 26.975 ... (5 kHz offset).
    rx.stations = { { 27.065e6, -60.0f, 4e3 }, { 27.355e6, -70.0f, 4e3 } };
    engine.sweep(settingsFor("PX"), 27.0e6, rx.now);
    assert(rx.run(engine) == ScanEngine::Event::SweepDone);
    found = frequencies(engine.found());
    assert(found.size() == 2 && near(found[0], 27.065e6) && near(found[1], 27.355e6));
}

void testPresets() {
    using handheld::ScanPreset;
    const auto& bands = handheld::bands();
    for (const auto& [preset, mode] : {
             std::pair{ ScanPreset::FM, (int)RADIO_IFACE_MODE_WFM },
             std::pair{ ScanPreset::Air, (int)RADIO_IFACE_MODE_AM },
             std::pair{ ScanPreset::Marine, (int)RADIO_IFACE_MODE_NFM } }) {
        auto ranges = handheld::scanPresetBands(preset);
        assert(ranges.size() == 1 && bands[ranges.front()].mode == mode);
    }
    for (ScanPreset preset : { ScanPreset::Shortwave, ScanPreset::ShortwaveSSB }) {
        auto ranges = handheld::scanPresetBands(preset);
        assert(ranges.size() > 1);
        double last = 0.0;
        for (int index : ranges) {
            const auto& band = bands[index];
            assert(band.hf && band.minHz > last && band.stepHz > 0 && band.bandwidthHz > 0);
            if (preset == ScanPreset::Shortwave) { assert(band.mode == RADIO_IFACE_MODE_AM); }
            else { assert(band.mode == RADIO_IFACE_MODE_USB || band.mode == RADIO_IFACE_MODE_LSB); }
            last = band.maxHz;
        }
    }
    assert(handheld::scanPresetBands(ScanPreset::CurrentBand).empty());
    assert(handheld::scanPresetBands(ScanPreset::Custom).empty());
}

void testReceptionEstimate() {
    Receiver rx;
    rx.dcSpike = false;
    rx.span = 200e3;
    rx.center = 6e6;
    rx.stations = { { rx.center, -55.0f, 2e3 } };
    double occupied = handheld::occupiedScanBandwidth(rx.spectrum(), rx.center, 7e3);
    assert(occupied >= 4e3 && occupied < 5.5e3);
    rx.stations[0].on = false;
    assert(handheld::occupiedScanBandwidth(rx.spectrum(), rx.center, 7e3) == 0.0);
    rx.bins = 64;
    assert(handheld::occupiedScanBandwidth(rx.spectrum(), rx.center, 7e3) == 0.0);
}

void testHoldWithZeroLinger() {
    Receiver rx;
    rx.center = rx.vfo = 88.1e6;
    rx.stations = { { 89.1e6, -50.0f, 90e3 } };
    ScanSettings fm = settingsFor("FM");
    fm.lingerSeconds = 0.0;
    ScanEngine engine;
    engine.scan(fm, rx.vfo, rx.now);
    assert(rx.run(engine) == ScanEngine::Event::Found);
    assert(engine.holding());
    engine.pause();
    rx.now += fm.settleSeconds + 1.0;
    assert(engine.update(rx.now, rx.spectrum()).command.kind == ScanEngine::Command::Kind::None);
    assert(engine.holding());
}

void testScan() {
    Receiver rx;
    rx.stations = { { 89.1e6, -50.0f, 90e3 }, { 95.3e6, -60.0f, 90e3 } };
    ScanSettings fm = settingsFor("FM");
    ScanEngine engine;
    rx.center = rx.vfo = 88.1e6;
    engine.scan(fm, rx.vfo, rx.now);
    assert(rx.run(engine) == ScanEngine::Event::Found && near(rx.vfo, 89.1e6));
    assert(engine.running() && engine.holding());

    // Stays while the station transmits...
    assert(rx.run(engine, 10.0) == ScanEngine::Event::None && near(rx.vfo, 89.1e6));
    // ...and moves on once it has been silent for the linger time.
    rx.stations[0].on = false;
    double silentAt = rx.now;
    assert(rx.run(engine) == ScanEngine::Event::Found && near(rx.vfo, 95.3e6));
    assert(rx.now - silentAt >= fm.lingerSeconds);

    // Pause keeps a silent station; resume leaves at once and wraps round.
    rx.stations[0].on = true;
    engine.pause();
    rx.stations[1].on = false;
    assert(rx.run(engine, 10.0) == ScanEngine::Event::None && near(rx.vfo, 95.3e6));
    engine.resume();
    assert(rx.run(engine) == ScanEngine::Event::Found && near(rx.vfo, 89.1e6));

    // An empty band keeps scanning rather than giving up.
    rx.stations.clear();
    assert(rx.run(engine, 120.0) == ScanEngine::Event::None && engine.running() && !engine.holding());
    engine.stop();
    assert(!engine.running());
}

void testStalledReceiver() {
    // The receiver ignores retunes (stopped): the engine gives up.
    Receiver rx;
    rx.stations.clear();
    ScanEngine engine;
    rx.center = rx.vfo = 100.1e6;
    engine.seek(settingsFor("FM"), rx.vfo, 1, rx.now);
    ScanEngine::Event event = ScanEngine::Event::None;
    for (int frame = 0; frame < 2000 && event == ScanEngine::Event::None; ++frame, rx.now += 1.0 / 15.0) {
        ScanEngine::Step step = engine.update(rx.now, rx.spectrum());
        if (step.command.kind == ScanEngine::Command::Kind::TuneChannel) { rx.execute(step.command); }
        event = step.event;
    }
    assert(event == ScanEngine::Event::NotFound && !engine.running());
}

}

// DSP-06: use real IQ windows and FFTW so an old carrier actually looks like
// a valid station at the wrong frequency if attributed to the new center.
static void testRetuneWithDelayedFFT() {
    constexpr int bins = 1024;
    constexpr double sampleRate = 1024000.0;
    constexpr double newCenter = 105e6;
    constexpr int oldTuning = 17;
    constexpr int newTuning = 18;
    dsp::stream<dsp::complex_t> iq;
    dsp::buffer::SpectrumFramer framer;
    framer.init(&iq, bins, 0);
    FFTPlan fft;
    assert(fft.resize(bins));

    auto submit = [&](int tuning, int toneBin, int start, int count) {
        for (int i = 0; i < count; ++i) {
            int sample = start + i;
            double phase = 2.0 * std::acos(-1.0) * toneBin * sample / bins;
            // A small impulse supplies a flat floor in addition to the tone.
            iq.writeBuf[i] = { (float)std::cos(phase) + (sample == 0 ? 0.25f : 0.0f), (float)std::sin(phase) };
        }
        iq.writeFormat = tuning;
        assert(iq.swap(count));
        assert(framer.run() == count);
    };
    auto spectrum = [&](std::vector<float>& levels, uint64_t serial) {
        assert(framer.out.tryRead() == bins);
        dsp::SpectrumFrame frame{ framer.out.readFormat, sampleRate, serial };
        for (int i = 0; i < bins; ++i) {
            float shift = i % 2 ? -1.0f : 1.0f;
            fft.in[i][0] = framer.out.readBuf[i].re * shift;
            fft.in[i][1] = framer.out.readBuf[i].im * shift;
        }
        framer.out.flush();
        fftwf_execute(fft.plan);
        for (int i = 0; i < bins; ++i) {
            float power = fft.out[i][0] * fft.out[i][0] + fft.out[i][1] * fft.out[i][1];
            levels[i] = 10.0f * std::log10(std::max(power, 1e-15f));
        }
        return frame;
    };

    ScanSettings settings;
    settings.grid = { 105.1e6, 105.4e6, 100e3, 0 };
    settings.channelWidthHz = 12500;
    settings.thresholdDb = 10.0f;
    ScanEngine engine;
    engine.seek(settings, newCenter, 1, 0.0);
    auto scan = [&](const std::vector<float>& levels) {
        return engine.update(1.0, Spectrum{ levels.data(), bins, newCenter - sampleRate / 2.0, sampleRate, newCenter });
    };

    // Old capture at 100 MHz with a +100 kHz carrier, delivered after retune.
    std::vector<float> oldLevels(bins);
    for (uint64_t serial = 1; serial <= 4; ++serial) {
        submit(oldTuning, 100, 0, bins);
        dsp::SpectrumFrame old = spectrum(oldLevels, serial);
        assert(old.tuning == oldTuning && old.usable(oldTuning, 0));
        if (old.usable(newTuning, 0)) { scan(oldLevels); }
        assert(engine.running());
    }
    auto falseStop = scan(oldLevels);
    assert(falseStop.event == ScanEngine::Event::Found && near(falseStop.command.frequencyHz, 105.1e6));
    engine.seek(settings, newCenter, 1, 0.0);

    // A partial old window and the first half of a new one must not produce
    // an FFT. Complete the new window with a carrier at the real station.
    submit(oldTuning, 100, 0, bins / 2);
    assert(framer.out.tryRead() == 0);
    submit(newTuning, 200, 0, bins / 2);
    assert(framer.out.tryRead() == 0);
    submit(newTuning, 200, bins / 2, bins / 2);
    std::vector<float> freshLevels(bins);
    dsp::SpectrumFrame fresh = spectrum(freshLevels, 5);
    assert(fresh.usable(newTuning, 0));
    assert(!fresh.usable(newTuning, fresh.serial));
    assert(!fresh.usable(newTuning, fresh.serial + 1));
    assert(!fresh.usable(newTuning + 1, 0)); // returning to the same center is a new tuning
    auto stop = scan(freshLevels);
    assert(stop.event == ScanEngine::Event::Found && near(stop.command.frequencyHz, 105.2e6));
    std::puts("PASS: scanner rejects a delayed FFT after retuning and finds the fresh carrier");
}

// Pure noise must give no station, whatever the FFT size per point: the raw
// bins did (about one channel in three); a carrier must still be found.
static void noiseIsNotAStation() {
    std::mt19937 rng(1);
    std::exponential_distribution<float> power(1.0f);
    const int raw = 8192;
    for (double rate : { 2.4e6, 1.024e6 }) {
        const double center = 9.6e6;
        std::vector<float> frame(raw), bins;
        for (float& v : frame) { v = 10.0f * std::log10(power(rng)) - 90.0f; }
        const double carrier = center + 100e3;
        for (bool withCarrier : { false, true }) {
            if (withCarrier) { frame[(int)((carrier - center + rate / 2.0) / (rate / raw))] = -60.0f; }
            int firstBin = 0;
            int group = poolScanBins(frame.data(), raw, 0, raw - 1, SCAN_POINTS, bins, firstBin);
            assert(group == 8 && firstBin == 0 && bins.size() == (size_t)SCAN_POINTS);
            Spectrum spectrum{ bins.data(), (int)bins.size(), center - rate / 2.0, rate, center };
            handheld::ChannelGrid grid{ center - rate, center + rate, 5e3, 0.0 };
            double from = center - rate * 0.4, to = center + rate * 0.4;
            float noise = handheld::noiseFloor(spectrum, from, to);
            auto found = handheld::detectStations(spectrum, grid, std::max(2.5e3, 2.0 * spectrum.binHz()), noise,
                10.0f, from, to, 2000.0);
            if (!withCarrier) { assert(found.empty()); }
            else { assert(found.size() == 1 && std::abs(found[0].frequencyHz - carrier) <= 5e3); }
        }
    }
}

// Narrow steps: a carrier anywhere inside a group of bins is reported on its own
// channel, not on the lowest one that touches the group.
static void narrowStepFrequency() {
    const int raw = 8192;
    for (double rate : { 2.4e6, 3.2e6 }) {
        for (double step : { 100.0, 5e3 }) {
            const double center = 7.1e6, binHz = rate / raw;
            for (int inGroup = 0; inGroup < 8; ++inGroup) {
                std::vector<float> frame(raw, -90.0f), bins;
                int bin = 4096 + 40 * 8 + inGroup;
                frame[bin] = -50.0f;
                const double carrier = center - rate / 2.0 + (bin + 0.5) * binHz;
                int firstBin = 0;
                poolScanBins(frame.data(), raw, 0, raw - 1, SCAN_POINTS, bins, firstBin);
                Spectrum spectrum{ bins.data(), (int)bins.size(), center - rate / 2.0, rate, center, frame.data(), raw };
                handheld::ChannelGrid grid{ center - rate, center + rate, step, 0.0 };
                auto found = handheld::detectStations(spectrum, grid, std::max(step * 0.5, 2.0 * spectrum.binHz()),
                    -90.0f, 10.0f, center - rate * 0.4, center + rate * 0.4, 2000.0);
                assert(found.size() == 1 && std::abs(found[0].frequencyHz - carrier) <= step * 0.5 + 1.0);
            }
        }
    }
}

// A preset with several bands: Seek and Scan take them in turn.
static void testBandRoute() {
    const auto& all = handheld::bands();
    std::vector<int> ranges = handheld::scanPresetBands(handheld::ScanPreset::Shortwave);
    assert(ranges.size() > 2);
    const handheld::Band& third = all[ranges[2]];
    std::vector<int> up = handheld::scanRoute(ranges, third.minHz, 1);
    assert(up.size() == ranges.size() && up[0] == ranges[2] && up[1] == ranges[3] && up.back() == ranges[1]);
    std::vector<int> down = handheld::scanRoute(ranges, third.maxHz, -1);
    assert(down[0] == ranges[2] && down[1] == ranges[1] && down[2] == ranges[0] && down[3] == ranges.back());
    // Between two bands: the next one ahead. Past the last: round to the first.
    assert(handheld::scanRoute(ranges, third.maxHz + 1.0, 1)[0] == ranges[3]);
    assert(handheld::scanRoute(ranges, 1e12, 1) == ranges);

    // Without wrap a band ends instead of starting over, with no retune.
    for (int direction : { 1, -1 }) {
        for (ScanEngine::Task task : { ScanEngine::Task::Seek, ScanEngine::Task::Scan }) {
            if (task == ScanEngine::Task::Scan && direction < 0) { continue; }
            Receiver rx;
            ScanSettings settings = settingsFor("FM");
            settings.wrap = false;
            ScanEngine engine;
            double from = direction > 0 ? 0.0 : 1e12;
            if (task == ScanEngine::Task::Seek) { engine.seek(settings, from, direction, rx.now); }
            else { engine.scan(settings, from, rx.now); }
            assert(rx.run(engine) == ScanEngine::Event::EndOfRange);
            assert(!engine.running() && rx.retunes > 5);
        }
    }
    // A station in the next leg is found from "outside the grid".
    Receiver rx;
    rx.stations = { { 88.3e6, -40.0f, 80e3 } };
    ScanSettings settings = settingsFor("FM");
    settings.wrap = false;
    ScanEngine engine;
    engine.seek(settings, 0.0, 1, rx.now);
    assert(rx.run(engine) == ScanEngine::Event::Found && near(rx.vfo, 88.3e6));
}

int main() {
    testBandRoute();
    narrowStepFrequency();
    noiseIsNotAStation();
    testRetuneWithDelayedFFT();
    testDetection();
    testSeek();
    testSweep();
    testPresets();
    testReceptionEstimate();
    testHoldWithZeroLinger();
    testScan();
    testStalledReceiver();
    std::puts("PASS: scanner seek, sweep and scan on simulated FM, shortwave and PX bands");
    return 0;
}
