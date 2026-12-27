#include "recording_ui.h"

#include <config.h>
#include <core.h>
#include <gui/gui.h>
#include <signal_path/signal_path.h>
#include <utils/flog.h>
#include <version.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#ifdef __linux__
#include <sys/utsname.h>
#endif

#ifndef SDRPP_GIT_COMMIT
#define SDRPP_GIT_COMMIT ""
#endif
#ifndef SDRPP_RTLSDR_VERSION
#define SDRPP_RTLSDR_VERSION ""
#endif

namespace fs = std::filesystem;
using nlohmann::json;
using recording::Format;

namespace handheld {

namespace {

constexpr const char* HANDHELD_VERSION = "0.9.0-experimental";
constexpr const char* CONFIG_KEY = "handheldRecording";
constexpr double SAMPLE_SECONDS = 0.25;

std::string readFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream text;
    if (file) { text << file.rdbuf(); }
    return text.str();
}

json textOrNull(const std::string& text) {
    return text.empty() ? json() : json(text);
}

double rounded(double value, double scale = 10.0) {
    return std::round(value * scale) / scale;
}

// "NAME=value" lines of /etc/os-release.
std::string releaseValue(const std::string& text, const std::string& key) {
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        if (line.rfind(key + "=", 0) != 0) { continue; }
        std::string value = line.substr(key.size() + 1);
        value.erase(std::remove(value.begin(), value.end(), '"'), value.end());
        return value;
    }
    return "";
}

// USB id of the connected RTL2832U, "" if none or more than one.
std::string dongleUsbId() {
    std::string found;
    std::error_code error;
    for (fs::directory_iterator it("/sys/bus/usb/devices", error), end; !error && it != end; it.increment(error)) {
        std::string vendor = readFile((it->path() / "idVendor").string()).substr(0, 4);
        std::string product = readFile((it->path() / "idProduct").string()).substr(0, 4);
        if (vendor != "0bda" || (product != "2832" && product != "2838")) { continue; }
        if (!found.empty()) { return ""; }
        found = vendor + ":" + product;
    }
    return found;
}

double environmentMegabytes(const char* name, double fallback) {
    const char* value = std::getenv(name);
    double megabytes = value ? std::atof(value) : 0.0;
    return megabytes > 0.0 ? megabytes : fallback;
}

json stationTemplate() {
    return {
        { "location", { { "enabled", false }, { "station_name", nullptr }, { "latitude", nullptr }, { "longitude", nullptr },
                          { "altitude_m", nullptr }, { "accuracy_m", nullptr }, { "locality", nullptr }, { "country", nullptr } } },
        { "antenna", { { "type", nullptr }, { "model", nullptr }, { "length_m", nullptr }, { "orientation", nullptr } } },
        { "frontend", { { "filters", nullptr }, { "amplifiers", nullptr } } },
        { "manual", { { "operator", nullptr }, { "station", nullptr }, { "antenna", nullptr }, { "equipment", nullptr },
                        { "locality", nullptr }, { "comments", nullptr }, { "rating", nullptr }, { "sinpo", nullptr },
                        { "tags", json::array() } } },
    };
}

}

void RecordingUI::Statistic::add(double value) {
    if (!std::isfinite(value)) { return; }
    min = count ? std::min(min, value) : value;
    max = count ? std::max(max, value) : value;
    sum += value;
    ++count;
}

json RecordingUI::Statistic::json(const char* prefix) const {
    std::string name = prefix;
    nlohmann::json out;
    out[name + "_min"] = count ? nlohmann::json(rounded(min)) : nlohmann::json();
    out[name + "_max"] = count ? nlohmann::json(rounded(max)) : nlohmann::json();
    out[name + "_mean"] = count ? nlohmann::json(rounded(sum / count)) : nlohmann::json();
    return out;
}

RecordingUI::~RecordingUI() {
    shutdown();
}

std::string RecordingUI::defaultDirectory() const {
    // ROCKNIX: the ROMs partition is writable, large and reachable from a PC.
    std::error_code error;
    if (fs::is_directory("/storage/roms", error)) { return "/storage/roms/sdrpp-recordings"; }
    return root + "/recordings";
}

std::vector<std::string> RecordingUI::directories() const {
    std::vector<std::string> list = { defaultDirectory() };
    std::error_code error;
    if (fs::is_directory("/storage/games-external", error)) { list.push_back("/storage/games-external/sdrpp-recordings"); }
    list.push_back(root + "/recordings");
    if (std::find(list.begin(), list.end(), options.directory) == list.end()) { list.push_back(options.directory); }
    list.erase(std::unique(list.begin(), list.end()), list.end());
    return list;
}

std::vector<Format> RecordingUI::formats() {
    std::vector<Format> list;
    for (Format format : { Format::WAV, Format::MP3, Format::FLAC }) {
        if (recording::formatAvailable(format)) { list.push_back(format); }
    }
    return list;
}

void RecordingUI::init(const std::string& rootDirectory, const RadioControls* radioControls, const SourceControls* sourceControls) {
    root = rootDirectory;
    radio = radioControls;
    source = sourceControls;

    core::configManager.acquire();
    json saved = core::configManager.conf.value(CONFIG_KEY, json::object());
    core::configManager.release();
    auto number = [&](const char* key, int fallback) {
        return saved.is_object() && saved.contains(key) && saved[key].is_number_integer() ? saved[key].get<int>() : fallback;
    };
    auto text = [&](const char* key) {
        return saved.is_object() && saved.contains(key) && saved[key].is_string() ? saved[key].get<std::string>() : std::string();
    };
    RecordingSettings loaded;
    std::string format = text("format");
    loaded.format = format == "mp3" ? Format::MP3 : format == "flac" ? Format::FLAC : Format::WAV;
    loaded.channels = number("channels", 0);
    loaded.mp3Bitrate = number("mp3Bitrate", 128);
    loaded.flacLevel = number("flacLevel", 0);
    loaded.prerollSeconds = number("prerollSeconds", 0);
    loaded.directory = text("directory");
    loaded.storeSerial = saved.is_object() && saved.contains("storeSerial") && saved["storeSerial"] == true;
    setSettings(loaded);

    loadProfile();

    // Things that do not change while running.
    std::string model = readFile("/proc/device-tree/model");
    std::string compatible = readFile("/proc/device-tree/compatible");
    if (!model.empty() && model.back() == '\0') { model.pop_back(); }
    std::vector<std::string> names;
    for (size_t at = 0; at < compatible.size();) {
        std::string name = compatible.substr(at, compatible.find('\0', at) - at);
        at += name.size() + 1;
        if (!name.empty()) { names.push_back(name); }
    }
    hardware = {
        { "device_model", textOrNull(model) },
        { "board", names.empty() ? json() : json(names.front()) },
        { "soc", names.size() < 2 ? json() : json(names.back()) },
        { "architecture", nullptr },
    };
    std::string release = readFile("/etc/os-release");
    software = {
        { "application", "SDR++ Handheld" },
        { "version", HANDHELD_VERSION },
        { "sdrpp_version", VERSION_STR },
        { "git_commit", textOrNull(SDRPP_GIT_COMMIT) },
        { "os_name", textOrNull(releaseValue(release, "OS_NAME").empty() ? releaseValue(release, "NAME") : releaseValue(release, "OS_NAME")) },
        { "os_version", textOrNull(releaseValue(release, "OS_VERSION").empty() ? releaseValue(release, "VERSION_ID") : releaseValue(release, "OS_VERSION")) },
        { "kernel", nullptr },
        { "librtlsdr_version", textOrNull(SDRPP_RTLSDR_VERSION) },
    };
#ifdef __linux__
    utsname system = {};
    if (!uname(&system)) {
        hardware["architecture"] = system.machine;
        software["kernel"] = system.release;
    }
#endif

    recovery = std::thread([directory = options.directory]() {
        int recovered = recording::recoverInterrupted(directory);
        if (recovered) { flog::warn("Recorder: {0} interrupted recording(s) marked incomplete", recovered); }
    });
}

void RecordingUI::loadProfile() {
    std::string path = root + "/station.json";
    profile = stationTemplate();
    stationBroken = stationUnreadable = false;
    std::error_code error;
    bool exists = fs::exists(path, error);
    std::ifstream file(path, std::ios::binary);
    if (error || (exists && !file)) {
        flog::warn("Recorder: station.json cannot be read, ignored");
        stationUnreadable = true;
        return;
    }
    std::string text = readFile(path);
    if (text.empty() && exists && (fs::file_size(path, error) != 0 || error)) {
        flog::warn("Recorder: station.json cannot be read, ignored");
        stationUnreadable = true;
        return;
    }
    if (text.empty()) {
        recording::writeAtomic(path, profile.dump(2) + "\n", false);
        return;
    }
    json saved = json::parse(text, nullptr, false);
    if (!saved.is_object()) {
        // Left alone: the listener may want to fix a typo in it.
        flog::warn("Recorder: station.json is not valid JSON, ignored");
        stationBroken = true;
        return;
    }
    for (auto& [section, values] : profile.items()) {
        if (!saved.contains(section) || !saved[section].is_object()) { continue; }
        for (auto& [key, value] : values.items()) {
            if (saved[section].contains(key)) { value = saved[section][key]; }
        }
    }
}

void RecordingUI::setStationValue(const char* section, const char* key, const json& value) {
    // Read again: the listener may have edited the file meanwhile.
    loadProfile();
    profile[section][key] = value;
    if (stationUnreadable) { return; }
    if (stationBroken) {
        std::error_code error;
        fs::rename(root + "/station.json", root + "/station.json.invalid", error);
        if (error) { return; }
        stationBroken = false;
    }
    recording::writeAtomic(root + "/station.json", profile.dump(2, ' ', false, json::error_handler_t::replace) + "\n", false);
}

void RecordingUI::setSettings(const RecordingSettings& value) {
    RecordingSettings next = value;
    if (!recording::formatAvailable(next.format)) { next.format = Format::WAV; }
    next.channels = std::clamp(next.channels, 0, 2);
    const int rates[] = { 64, 96, 128, 192, 256, 320 };
    if (std::find(std::begin(rates), std::end(rates), next.mp3Bitrate) == std::end(rates)) { next.mp3Bitrate = 128; }
    next.flacLevel = std::clamp(next.flacLevel, 0, 8);
    const int prerolls[] = { 0, 5, 10, 30, 60 };
    if (std::find(std::begin(prerolls), std::end(prerolls), next.prerollSeconds) == std::end(prerolls)) { next.prerollSeconds = 0; }
    if (next.directory.empty() || next.directory[0] != '/') { next.directory = defaultDirectory(); }
    bool changed = next.format != options.format || next.channels != options.channels || next.mp3Bitrate != options.mp3Bitrate ||
        next.flacLevel != options.flacLevel || next.prerollSeconds != options.prerollSeconds ||
        next.directory != options.directory || next.storeSerial != options.storeSerial;
    bool first = options.directory.empty();
    options = next;
    freeReadAt = -10.0;
    if (changed && !first) { saveSettings(); }
}

void RecordingUI::saveSettings() {
    core::configManager.acquire();
    core::configManager.conf[CONFIG_KEY] = {
        { "format", recording::formatExtension(options.format) },
        { "channels", options.channels },
        { "mp3Bitrate", options.mp3Bitrate },
        { "flacLevel", options.flacLevel },
        { "prerollSeconds", options.prerollSeconds },
        { "directory", options.directory },
        { "storeSerial", options.storeSerial },
    };
    core::configManager.release(true);
}

uint64_t RecordingUI::freeBytes(double now) {
    if (now - freeReadAt < 2.0) { return freeCached; }
    freeReadAt = now;
    std::error_code error;
    fs::path path = options.directory;
    while (!path.empty() && path != path.root_path() && !fs::exists(path, error)) { path = path.parent_path(); }
    fs::space_info space = fs::space(path, error);
    freeCached = error ? 0 : space.available;
    return freeCached;
}

int RecordingUI::channelCount() const {
    if (options.channels) { return options.channels; }
    return radio && radio->available() && radio->mode() == RADIO_IFACE_MODE_WFM && radio->stereo() ? 2 : 1;
}

// AM, SSB and CW come out of an AGC aimed at full scale, so their peaks go
// well above it: record them with headroom. The speaker is not affected.
static float captureGainDb(int mode) {
    switch (mode) {
    case RADIO_IFACE_MODE_AM:
    case RADIO_IFACE_MODE_DSB:
    case RADIO_IFACE_MODE_USB:
    case RADIO_IFACE_MODE_LSB:
    case RADIO_IFACE_MODE_CW: return -12.0f;
    default: return 0.0f;
    }
}

void RecordingUI::audioHandler(dsp::stereo_t* data, int count, void* ctx) {
    RecordingUI* _this = (RecordingUI*)ctx;
    _this->recorder.push((const float*)data, count, _this->tap->readFormat);
}

void RecordingUI::attach(const std::string& stream) {
    if (tap && tapStream == stream) { return; }
    detach();
    if (!sigpath::sinkManager.streamExists(stream)) { return; }
    // This branch of the stream is taken before volume and mute.
    tap = sigpath::sinkManager.bindStream(stream);
    if (!tap) { return; }
    tapStream = stream;
    handler = std::make_unique<dsp::sink::Handler<dsp::stereo_t>>();
    handler->init(tap, audioHandler, this);
    handler->start();
}

void RecordingUI::detach() {
    if (!tap) { return; }
    handler->stop();
    if (sigpath::sinkManager.streamExists(tapStream)) { sigpath::sinkManager.unbindStream(tapStream, tap); }
    handler.reset();
    tap = nullptr;
    tapStream.clear();
}

json RecordingUI::locationJson() const {
    const json& location = profile["location"];
    if (location.value("enabled", json()) != true) { return nullptr; }
    json out = location;
    out.erase("enabled");
    out["source"] = "manual";
    out["maidenhead"] = nullptr;
    if (out["latitude"].is_number() && out["longitude"].is_number()) {
        out["maidenhead"] = textOrNull(recording::maidenhead(out["latitude"], out["longitude"]));
    }
    return out;
}

json RecordingUI::context() {
    json signal = {
        { "level_unit", "dBFS" },
        { "level_source", "strongest FFT bin inside the filter, uncalibrated" },
        { "snr_unit", "dB" },
        { "snr_source", "that bin over the mean of the adjacent bins" },
        { "level_last", level.count ? json(rounded(lastLevel)) : json() },
        { "snr_last", snr.count ? json(rounded(lastSnr)) : json() },
        { "samples", level.count },
        { "signal_losses", signalLosses },
        { "audio_interruptions", interruptions },
    };
    signal.update(level.json("level"));
    signal.update(noise.json("noise_floor"));
    signal.update(snr.json("snr"));

    json station = {
        { "name", textOrNull(stationName) },
        { "memory_name", textOrNull(memoryName) },
        { "callsign", nullptr },
        { "country", nullptr },
        { "language", nullptr },
        { "service", nullptr },
        { "transmission_type", nullptr },
        { "rds", rds },
        { "notes", nullptr },
    };

    return {
        { "rf", rf },
        { "signal", signal },
        { "station", station },
        { "receiver_hardware", hardware },
        { "antenna", profile["antenna"] },
        { "frontend", profile["frontend"] },
        { "software", software },
        { "location", locationJson() },
        { "manual", profile["manual"] },
    };
}

void RecordingUI::sample(const ReceptionState& state, double now) {
    bool active = recorder.active();
    json next = {
        { "tuned_frequency_hz", std::llround(gui::mainWindow.getTunedFrequency()) },
        { "center_frequency_hz", std::llround(gui::waterfall.getCenterFrequency()) },
        { "band", textOrNull(state.band) },
        { "source", textOrNull(sigpath::sourceManager.getSelectedSourceName()) },
        { "mode", nullptr },
        { "filter_bandwidth_hz", nullptr },
        { "squelch_enabled", nullptr },
        { "squelch_level_db", nullptr },
        { "deemphasis_us", nullptr },
        { "stereo", nullptr },
        { "rds_enabled", nullptr },
        { "iq_sample_rate_hz", nullptr },
        { "tuner_gain_db", nullptr },
        { "tuner_agc", nullptr },
        { "rtl_agc", nullptr },
        { "offset_tuning", nullptr },
        { "direct_sampling", nullptr },
        { "ppm", nullptr },
        { "bias_tee", nullptr },
    };
    if (radio->available()) {
        bool wfm = radio->mode() == RADIO_IFACE_MODE_WFM;
        next["mode"] = radio->modeName();
        next["filter_bandwidth_hz"] = std::llround(radio->bandwidth());
        next["squelch_enabled"] = radio->squelchEnabled();
        next["squelch_level_db"] = radio->squelchEnabled() ? json(rounded(radio->squelchLevel())) : json();
        next["deemphasis_us"] = radio->deemphasis();
        if (wfm) {
            next["stereo"] = radio->stereo();
            next["rds_enabled"] = radio->rds();
        }
    }
    if (source->available()) {
        SourceControlHardware details = source->hardware();
        next["iq_sample_rate_hz"] = std::llround(source->sampleRate());
        next["tuner_agc"] = source->agc();
        next["tuner_gain_db"] = !source->agc() && source->gainAvailable() ? json(rounded(source->gainDb())) : json();
        next["rtl_agc"] = details.rtlAgc;
        next["offset_tuning"] = details.offsetTuning;
        next["direct_sampling"] = source->directSampling();
        next["ppm"] = source->ppm();
        next["bias_tee"] = source->biasT();
        hardware["dongle"] = {
            { "manufacturer", textOrNull(details.manufacturer) },
            { "product", textOrNull(details.product) },
            { "tuner", textOrNull(details.tuner) },
            { "usb_id", hardware.contains("dongle") ? hardware["dongle"]["usb_id"] : textOrNull(dongleUsbId()) },
            // Only with the listener's consent: it identifies the unit.
            { "serial", options.storeSerial ? textOrNull(details.serial) : json() },
        };
    }

    if (active) {
        // The frequency is reported once it stays put: tuning and scanning
        // would otherwise fill the file with events.
        double frequency = next["tuned_frequency_hz"].get<double>();
        if (frequency != reportedFrequency && frequency == lastFrequency && now - frequencyChangedAt >= 1.0) {
            recorder.addEvent("frequency_change", { { "from_hz", (long long)reportedFrequency }, { "to_hz", (long long)frequency } });
            reportedFrequency = frequency;
        }
        static const std::pair<const char*, const char*> WATCHED[] = { { "mode", "mode_change" }, { "band", "band_change" },
            { "filter_bandwidth_hz", "bandwidth_change" }, { "tuner_gain_db", "gain_change" }, { "tuner_agc", "agc_change" },
            { "rtl_agc", "agc_change" }, { "squelch_enabled", "squelch_change" }, { "squelch_level_db", "squelch_change" },
            { "stereo", "stereo_change" }, { "bias_tee", "bias_tee_change" }, { "iq_sample_rate_hz", "iq_sample_rate_change" } };
        for (const auto& [key, type] : WATCHED) {
            if (rf.contains(key) && rf[key] != next[key]) {
                recorder.addEvent(type, { { "field", key }, { "from", rf[key] }, { "to", next[key] } });
            }
        }
    }
    rf = next;
    memoryName = state.memoryName;

    if (radio->available() && radio->mode() == RADIO_IFACE_MODE_WFM && radio->rds()) {
        RadioRdsInfo info = radio->rdsInfo();
        if (!info.name.empty() || !info.text.empty() || info.pi >= 0) {
            char code[8] = {};
            if (info.pi >= 0) { std::snprintf(code, sizeof(code), "%04X", info.pi & 0xffff); }
            std::string previous = rds.is_object() && rds["ps"].is_string() ? rds["ps"].get<std::string>() : "";
            rds = {
                { "pi", textOrNull(code) },
                { "ps", textOrNull(info.name) },
                { "pty", info.programType >= 0 ? json(info.programType) : json() },
                { "radiotext", textOrNull(info.text) },
                { "alternate_frequencies_hz", nullptr },
            };
            if (!info.name.empty()) {
                stationName = info.name;
                if (active && info.name != previous) { recorder.addEvent("rds_change", { { "ps", info.name }, { "pi", textOrNull(code) } }); }
            }
        }
    }

    // Both exactly zero: the spectrum has not been measured yet, so there is
    // nothing to report (a real bin is never exactly 0 dBFS with 0 dB SNR).
    // Without new audio there is no new spectrum, only the last values again.
    uint64_t captured = recorder.capturedFrames();
    bool stale = captured == sampledCaptured;
    sampledCaptured = captured;
    if (!active || stale || (gui::waterfall.selectedVFOSNR == 0.0f && gui::waterfall.selectedVFOStrength == 0.0f)) { return; }
    lastSnr = gui::waterfall.selectedVFOSNR;
    lastLevel = gui::waterfall.selectedVFOStrength;
    level.add(lastLevel);
    noise.add(lastLevel - lastSnr);
    snr.add(lastSnr);
    if (!signalLost && lastSnr < 3.0f) {
        if (weakSince < 0.0) { weakSince = now; }
        else if (now - weakSince >= 3.0) {
            signalLost = true;
            ++signalLosses;
            recorder.addEvent("signal_lost", { { "snr_db", rounded(lastSnr) } });
        }
    }
    else if (lastSnr >= 6.0f) {
        weakSince = -1.0;
        if (signalLost) { recorder.addEvent("signal_recovered", { { "snr_db", rounded(lastSnr) } }); }
        signalLost = false;
    }
}

bool RecordingUI::startFile(const ReceptionState& state) {
    double now = ImGui::GetTime();
    level = noise = snr = Statistic();
    signalLosses = interruptions = 0;
    signalLost = false;
    weakSince = -1.0;
    audioSeenAt = now;
    audioMissing = false;
    rds = nullptr;
    stationName.clear();
    hardware.erase("dongle");
    sample(state, now);
    lastSample = lastContext = now;
    reportedFrequency = lastFrequency = rf["tuned_frequency_hz"].get<double>();
    hardware["controller_profile"] = textOrNull(state.controllerProfile);

    recording::StartRequest request;
    request.directory = options.directory;
    request.format = options.format;
    request.options.mp3Bitrate = options.mp3Bitrate;
    request.options.flacLevel = options.flacLevel;
    request.channels = fileChannels;
    request.label = recording::frequencyLabel(reportedFrequency);
    if (rf["mode"].is_string()) { request.label += "_" + rf["mode"].get<std::string>(); }
    if (!stationName.empty()) { request.label += "_" + stationName; }
    request.sessionId = sessionId;
    request.part = part;
    request.context = context();
    request.minFreeBytes = (uint64_t)(environmentMegabytes("SDRPP_REC_MIN_FREE_MB", 64.0) * 1048576.0);
    request.maxFileBytes = (uint64_t)(environmentMegabytes("SDRPP_REC_MAX_FILE_MB", 1900.0) * 1048576.0);
    return recorder.start(request);
}

std::string RecordingUI::start(const ReceptionState& state) {
    if (wanted) { return ""; }
    if (!state.playing) { return "START THE RECEIVER FIRST"; }
    if (recorder.active() || recorder.tailPending()) { return "STILL SAVING THE LAST FILE"; }
    // A file that just closed is not the one about to start.
    reported = recorder.status().finished;
    attach(state.stream);
    if (!tap) { return "NO AUDIO STREAM"; }
    rate = (int)std::lround(sigpath::sinkManager.getStreamSampleRate(state.stream));
    if (!recorder.configure(rate, options.prerollSeconds)) { return "UNSUPPORTED AUDIO FORMAT"; }
    if (recovery.joinable()) { recovery.join(); }
    sessionId = recording::makeUuid();
    part = 1;
    fileChannels = channelCount();
    if (!startFile(state)) {
        std::string error = recorder.status().error;
        return "CANNOT RECORD: " + error;
    }
    wanted = true;
    restart = false;
    return std::string("RECORDING ") + recording::formatName(options.format);
}

void RecordingUI::stop() {
    if (!wanted && !recorder.active()) { return; }
    wanted = false;
    restart = false;
    recorder.updateContext(context());
    recorder.stop("user");
}

std::string RecordingUI::update(const ReceptionState& state, double now) {
    std::string message;
    // Before the tap is attached, so the first captured audio already has it.
    recorder.setGain(captureGainDb(radio && radio->available() ? radio->mode() : -1));
    bool exists = sigpath::sinkManager.streamExists(state.stream);
    bool wantTap = exists && (wanted || options.prerollSeconds > 0);
    if (tap && !sigpath::sinkManager.streamExists(tapStream)) { detach(); }

    if (wantTap) {
        attach(state.stream);
        int current = (int)std::lround(sigpath::sinkManager.getStreamSampleRate(state.stream));
        if (recorder.active()) {
            // Blocks that say their rate end the file themselves, exactly where
            // it changes. Otherwise all that is known is the stream's rate.
            if (!recorder.ratesTagged() && current != rate && recorder.status().state == recording::Status::State::Recording) {
                recorder.addEvent("audio_sample_rate_change", { { "from_hz", rate }, { "to_hz", current } });
                recorder.updateContext(context());
                recorder.stop("format_change");
                restart = wanted;
            }
        }
        else if (tap && !recorder.tailPending()) {
            rate = current;
            recorder.configure(rate, options.prerollSeconds);
        }
    }
    else if (!recorder.active() && !recorder.tailPending()) {
        detach();
        recorder.release();
    }

    recording::Status status = recorder.status();
    if (status.finished != reported) {
        reported = status.finished;
        bool tail = recorder.tailPending();
        bool again = tail || (wanted && (restart || status.reason == "size_limit" || status.reason == "format_change"));
        restart = false;
        if (again && tap) {
            rate = recorder.ratesTagged() ? recorder.nextSampleRate() : (int)std::lround(sigpath::sinkManager.getStreamSampleRate(state.stream));
        }
        bool ready = again && tap && recorder.configure(rate, options.prerollSeconds);
        // A new rate threw the buffer away: nothing is left to end on.
        if (ready && tail && !recorder.tailPending()) { ready = wanted; }
        if (ready) {
            ++part;
            again = startFile(state);
        }
        else { again = false; }
        if (!again) {
            recorder.abandonSplit();
            wanted = false;
            if (!status.error.empty()) { message = "RECORDING FAILED: " + status.error; }
            else if (status.reason == "disk_full") { message = "DISK FULL - RECORDING SAVED"; }
            else if (!status.file.empty()) { message = "SAVED " + status.file; }
        }
    }

    // What the history holds must belong to what is tuned now.
    double frequency = std::round(gui::mainWindow.getTunedFrequency());
    int mode = radio->available() ? radio->mode() : -1;
    if (frequency != lastFrequency || mode != lastMode) {
        if (recorder.status().state != recording::Status::State::Recording) { recorder.discardPreroll(); }
        lastFrequency = frequency;
        lastMode = mode;
        frequencyChangedAt = now;
        // What was heard before belongs to another station.
        rds = nullptr;
        stationName.clear();
    }
    if (wasPlaying && !state.playing) {
        if (recorder.active()) {
            recorder.updateContext(context());
            recorder.stop("receiver_stopped");
            wanted = false;
            restart = false;
        }
        recorder.discardPreroll();
    }
    wasPlaying = state.playing;

    if (!recorder.active()) { return message; }

    // A pulled dongle leaves the receiver "playing" with no audio.
    uint64_t captured = recorder.capturedFrames();
    if (captured != lastCaptured) {
        lastCaptured = captured;
        audioSeenAt = now;
        if (audioMissing) { recorder.addEvent("audio_resumed"); }
        audioMissing = false;
    }
    else if (!audioMissing && now - audioSeenAt > 3.0) {
        audioMissing = true;
        ++interruptions;
        recorder.addEvent("audio_interrupted");
    }
    else if (audioMissing && now - audioSeenAt > 30.0) {
        recorder.updateContext(context());
        recorder.stop("no_audio");
        wanted = false;
        restart = false;
    }

    if (now - lastSample >= SAMPLE_SECONDS) {
        lastSample = now;
        sample(state, now);
    }
    if (now - lastContext >= 5.0) {
        lastContext = now;
        recorder.updateContext(context());
    }
    return message;
}

void RecordingUI::shutdown() {
    if (recovery.joinable()) { recovery.join(); }
    if (recorder.active() && radio) { recorder.updateContext(context()); }
    wanted = false;
    restart = false;
    recorder.shutdown("shutdown");
    detach();
    recorder.release();
}

}
