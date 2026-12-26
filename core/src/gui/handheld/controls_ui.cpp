// HandheldUI: the Recording, Station and Controls screens and what drives
// them (shortcuts, button capture and the test script).

#include "handheld_ui.h"
#include "bands.h"

#include <backend.h>
#include <config.h>
#include <core.h>
#include <gui/gui.h>
#include <signal_path/signal_path.h>
#include <utils/flog.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

using handheld::Action;
using handheld::Button;
using handheld::Function;
using handheld::Shortcut;
using recording::Format;
using nlohmann::json;

namespace {

constexpr double CAPTURE_SECONDS = 5.0;

std::string readText(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream text;
    if (file) { text << file.rdbuf(); }
    return text.str();
}

std::string sizeText(uint64_t bytes) {
    char text[32];
    if (bytes >= (1ull << 30)) { std::snprintf(text, sizeof(text), "%.1f GB", bytes / 1073741824.0); }
    else { std::snprintf(text, sizeof(text), "%.1f MB", bytes / 1048576.0); }
    return text;
}

std::string timeText(double seconds) {
    char text[32];
    int total = (int)seconds;
    std::snprintf(text, sizeof(text), "%d:%02d:%02d", total / 3600, total / 60 % 60, total % 60);
    return text;
}

// The next entry of a list, without wrapping past its ends.
template <typename T>
T stepped(const std::vector<T>& list, const T& current, int direction) {
    int index = (int)(std::find(list.begin(), list.end(), current) - list.begin());
    if (index >= (int)list.size()) { index = 0; }
    return list[std::clamp(index + direction, 0, (int)list.size() - 1)];
}

// Left/right step, A cycles.
template <typename T>
T cycled(const std::vector<T>& list, const T& current) {
    size_t index = std::find(list.begin(), list.end(), current) - list.begin();
    return list[(index + 1) % list.size()];
}

std::string folderName(const std::string& path) {
    if (path == "/storage/roms/sdrpp-recordings") { return "ROMS"; }
    if (path.rfind("/storage/games-external/", 0) == 0) { return "SD CARD 2"; }
    size_t slash = path.find_last_of('/');
    std::string last = slash == std::string::npos ? path : path.substr(slash + 1);
    return last.size() > 16 ? last.substr(0, 16) : last;
}

}

// ---------------------------------------------------------------------------
// Recording

handheld::ReceptionState HandheldUI::receptionState() {
    handheld::ReceptionState state;
    state.stream = audioStreamName();
    state.band = bandName();
    state.playing = gui::mainWindow.isPlaying();
    state.snrThreshold = scannerThreshold;
    state.controllerProfile = profileInUse().id;
    double frequency = gui::mainWindow.getTunedFrequency();
    for (const FrequencyManagerBookmark& bookmark : bookmarks) {
        if (std::abs(bookmark.frequency - frequency) <= std::max(100.0, bookmark.bandwidth / 4.0)) {
            state.memoryName = bookmark.name;
            break;
        }
    }
    return state;
}

void HandheldUI::updateRecording() {
    std::string message = recording.update(receptionState(), ImGui::GetTime());
    if (!message.empty()) { showToast(message); }
}

void HandheldUI::toggleRecording() {
    if (recording.recording()) {
        recording.stop();
        showToast("RECORDING STOPPED");
        return;
    }
    refreshBookmarks();
    std::string message = recording.start(receptionState());
    if (!message.empty()) { showToast(message); }
}

void HandheldUI::shutdown() {
    recording.shutdown();
}

HandheldUI::Panel HandheldUI::recordingPanel() {
    handheld::RecordingSettings settings = recording.settings();
    recording::Status status = recording.status();
    bool busy = recording.recording() || status.state != recording::Status::State::Idle;

    // Format choices only change between recordings.
    auto change = [this, busy](std::function<void(handheld::RecordingSettings&)> edit) {
        if (busy) {
            showToast("STOP RECORDING FIRST");
            return;
        }
        handheld::RecordingSettings next = recording.settings();
        edit(next);
        recording.setSettings(next);
    };
    auto choice = [&](const std::string& label, const std::string& value, const std::vector<int>& list, int handheld::RecordingSettings::*field) {
        int current = settings.*field;
        return MenuItem{ label, value,
            [change, list, current, field](int direction) { change([&](handheld::RecordingSettings& s) { s.*field = stepped(list, current, direction); }); },
            [change, list, current, field]() { change([&](handheld::RecordingSettings& s) { s.*field = cycled(list, current); }); } };
    };

    Panel panel;
    panel.title = "RECORDING";
    panel.items.push_back({ "Record", busy ? "STOP" : "START", {}, [this]() { toggleRecording(); } });

    std::vector<Format> formats = handheld::RecordingUI::formats();
    Format format = settings.format;
    panel.items.push_back({ "Format", recording::formatName(format),
        [change, formats, format](int direction) { change([&](handheld::RecordingSettings& s) { s.format = stepped(formats, format, direction); }); },
        [change, formats, format]() { change([&](handheld::RecordingSettings& s) { s.format = cycled(formats, format); }); } });
    std::string channels = settings.channels == 1 ? "MONO" : settings.channels == 2 ? "STEREO"
        : recording.channelCount() == 2 ? "AUTO (STEREO)" : "AUTO (MONO)";
    panel.items.push_back(choice("Channels", channels, { 0, 1, 2 }, &handheld::RecordingSettings::channels));
    if (format == Format::MP3) {
        panel.items.push_back(choice("MP3 bitrate", std::to_string(settings.mp3Bitrate) + " kbps",
            { 64, 96, 128, 192, 256, 320 }, &handheld::RecordingSettings::mp3Bitrate));
    }
    if (format == Format::FLAC) {
        panel.items.push_back(choice("FLAC level", std::to_string(settings.flacLevel),
            { 0, 1, 2, 3, 4, 5, 6, 7, 8 }, &handheld::RecordingSettings::flacLevel));
    }
    panel.items.push_back(choice("Pre-record", settings.prerollSeconds ? std::to_string(settings.prerollSeconds) + " s" : "OFF",
        { 0, 5, 10, 30, 60 }, &handheld::RecordingSettings::prerollSeconds));

    std::vector<std::string> folders = recording.directories();
    std::string folder = settings.directory;
    panel.items.push_back({ "Folder", folderName(folder),
        [change, folders, folder](int direction) { change([&](handheld::RecordingSettings& s) { s.directory = stepped(folders, folder, direction); }); },
        [change, folders, folder]() { change([&](handheld::RecordingSettings& s) { s.directory = cycled(folders, folder); }); } });
    panel.items.push_back({ "Station data", "", {}, [this]() {
        openScreen(Screen::Station);
    }, true });

    double now = ImGui::GetTime();
    panel.items.push_back({ "Free space", sizeText(recording.freeBytes(now)), {}, {} });
    int rate = recording.sampleRate() ? recording.sampleRate() : 48000;
    recording::EncoderOptions options;
    options.mp3Bitrate = settings.mp3Bitrate;
    uint64_t hourly = recording::bytesPerHour(format, options, rate, recording.channelCount());
    panel.items.push_back({ "Per hour", hourly ? sizeText(hourly) : "VARIES", {}, {} });
    if (status.state != recording::Status::State::Idle) {
        panel.items.push_back({ "Duration", timeText(status.seconds), {}, {} });
        panel.items.push_back({ "Size", sizeText(status.bytes), {}, {} });
        if (status.droppedFrames) { panel.items.push_back({ "Dropped", std::to_string(status.droppedFrames), {}, {} }); }
    }
    else if (settings.prerollSeconds) {
        panel.items.push_back({ "History", std::to_string((int)recording.prerollAvailable()) + " s", {}, {} });
    }
    panel.hints = handheld::widgets::panelHints(!handheldOnly);
    return panel;
}

HandheldUI::Panel HandheldUI::stationPanel() {
    static const double STEPS[] = { 10.0, 1.0, 0.1, 0.01, 0.001, 0.0001 };
    static int stepIndex = 1;
    json location = recording.station()["location"];
    json antenna = recording.station()["antenna"];
    bool enabled = location["enabled"] == true;

    Panel panel;
    panel.title = "STATION DATA";
    panel.items.push_back({ "Save location", enabled ? "ON" : "OFF",
        [this](int direction) { recording.setStationValue("location", "enabled", direction > 0); },
        [this, enabled]() { recording.setStationValue("location", "enabled", !enabled); } });
    if (enabled) {
        auto coordinate = [this, &location](const char* label, const char* key, double limit) {
            bool known = location[key].is_number();
            double value = known ? location[key].get<double>() : 0.0;
            char text[24];
            std::snprintf(text, sizeof(text), "%.4f", value);
            return MenuItem{ label, known ? text : "NOT SET", [this, key, value, limit](int direction) {
                double next = std::clamp(value + direction * STEPS[stepIndex], -limit, limit);
                recording.setStationValue("location", key, std::round(next * 10000.0) / 10000.0);
            }, {} };
        };
        char step[16];
        std::snprintf(step, sizeof(step), "%g", STEPS[stepIndex]);
        panel.items.push_back({ "Step (degrees)", step,
            [](int direction) { stepIndex = std::clamp(stepIndex + direction, 0, 5); },
            []() { stepIndex = (stepIndex + 1) % 6; } });
        panel.items.push_back(coordinate("Latitude", "latitude", 90.0));
        panel.items.push_back(coordinate("Longitude", "longitude", 180.0));
        std::string grid = location["latitude"].is_number() && location["longitude"].is_number()
            ? recording::maidenhead(location["latitude"], location["longitude"]) : "";
        panel.items.push_back({ "Grid locator", grid.empty() ? "-" : grid, {}, {} });
    }

    static const std::vector<std::string> ANTENNAS = { "NOT SET", "whip", "telescopic", "dipole", "long wire", "loop", "discone", "yagi", "active" };
    std::string type = antenna["type"].is_string() ? antenna["type"].get<std::string>() : "NOT SET";
    auto setAntenna = [this](const std::string& next) {
        recording.setStationValue("antenna", "type", next == "NOT SET" ? json() : json(next));
    };
    panel.items.push_back({ "Antenna", type,
        [setAntenna, type](int direction) { setAntenna(stepped(ANTENNAS, type, direction)); },
        [setAntenna, type]() { setAntenna(cycled(ANTENNAS, type)); } });
    bool serial = recording.settings().storeSerial;
    auto setSerial = [this](bool value) {
        handheld::RecordingSettings next = recording.settings();
        next.storeSerial = value;
        recording.setSettings(next);
    };
    panel.items.push_back({ "Dongle serial", serial ? "SAVE" : "OMIT",
        [setSerial](int direction) { setSerial(direction > 0); }, [setSerial, serial]() { setSerial(!serial); } });
    panel.note = "Stored only in your files. Names and comments: edit station.json in the app folder.";
    panel.hints = handheld::widgets::panelHints(!handheldOnly);
    return panel;
}

// ---------------------------------------------------------------------------
// Controls

void HandheldUI::loadControls() {
    std::string tree = readText("/proc/device-tree/model") + " " + readText("/proc/device-tree/compatible");
    std::replace(tree.begin(), tree.end(), '\0', ' ');
    detectedProfile = handheld::detectProfile(tree);

    core::configManager.acquire();
    json saved = core::configManager.conf["handheldControls"];
    core::configManager.release();
    std::string problem;
    handheld::ControlConfig config = handheld::fromJson(saved, &problem);
    if (!problem.empty()) {
        flog::warn("Handheld input: {0}; using the default for that part", problem);
        showToast("BAD CONTROL SETTINGS - DEFAULTS USED");
    }
    applyControls(config, false);
    flog::info("Handheld input: profile {0} (detected: {1}), A/B swap {2}, X/Y swap {3}", config.profile,
        detectedProfile.empty() ? "none" : detectedProfile, config.swapAB ? "on" : "off", config.swapXY ? "on" : "off");
}

void HandheldUI::applyControls(const handheld::ControlConfig& config, bool save) {
    input.setControls(config);
    if (!save) { return; }
    core::configManager.acquire();
    json next = handheld::toJson(config);
    json saved = core::configManager.conf["handheldControls"];
    // The custom mapping survives a visit to the ready-made profiles.
    if (config.profile == "custom") { next["custom"] = handheld::toJson(config); }
    else if (saved.is_object() && saved.contains("custom")) { next["custom"] = saved["custom"]; }
    core::configManager.conf["handheldControls"] = next;
    core::configManager.release(true);
}

void HandheldUI::resetControls() {
    captureFunction = captureShortcut = -1;
    input.cancelCapture();
    applyControls(handheld::ControlConfig());
    flog::info("Handheld input: controls restored to defaults");
}

void HandheldUI::selectProfile(int direction) {
    std::vector<std::string> ids;
    for (const handheld::ProfileInfo& profile : handheld::profiles()) { ids.push_back(profile.id); }
    std::string next = stepped(ids, input.controls().profile, direction);
    if (next == input.controls().profile) { return; }

    handheld::ControlConfig config;
    if (next == "custom") {
        core::configManager.acquire();
        json saved = core::configManager.conf["handheldControls"];
        core::configManager.release();
        config = saved.is_object() && saved.contains("custom") ? handheld::fromJson(saved["custom"]) : input.controls();
    }
    if (next != "custom") {
        // Which physical button is A does not depend on the profile picked.
        config.swapAB = input.controls().swapAB;
        config.swapXY = input.controls().swapXY;
    }
    config.profile = next;
    applyControls(config);
}

const handheld::ProfileInfo& HandheldUI::profileInUse() const {
    return handheld::effectiveProfile(input.controls().profile, detectedProfile);
}

// The button to press on the device for that logical one: the swaps undone.
handheld::Button HandheldUI::printed(handheld::Button button) const {
    using handheld::Button;
    const handheld::ControlConfig& config = input.controls();
    if (config.swapAB && (button == Button::A || button == Button::B)) { return button == Button::A ? Button::B : Button::A; }
    if (config.swapXY && (button == Button::X || button == Button::Y)) { return button == Button::X ? Button::Y : Button::X; }
    return button;
}

std::string HandheldUI::buttonLabel(Function function) const {
    return handheld::buttonName(printed(input.controls().binding(function)));
}

void HandheldUI::startCapture(int function, int shortcut) {
    captureFunction = function;
    captureShortcut = shortcut;
    captureUntil = ImGui::GetTime() + CAPTURE_SECONDS;
    input.beginCapture();
}

void HandheldUI::updateCapture() {
    if (captureFunction < 0 && captureShortcut < 0) { return; }
    // Leaving the screen any other way abandons the capture.
    bool here = screen == (captureFunction >= 0 ? Screen::ButtonMapping : Screen::Shortcuts);
    handheld::Chord chord;
    bool done = input.captureResult(chord);
    if (!done) {
        if (!here || !input.capturing() || (ImGui::GetTime() > captureUntil && !input.captureProgress().assigned())) {
            input.cancelCapture();
            captureFunction = captureShortcut = -1;
            if (here) { showToast("CANCELLED"); }
        }
        return;
    }

    handheld::ControlConfig config = input.controls();
    if (captureFunction >= 0) {
        Function function = (Function)captureFunction;
        // With two buttons pressed, the last one is meant.
        if (!handheld::isBindable(chord.button)) {
            showToast("THE D-PAD ALWAYS NAVIGATES");
        }
        else {
            Function other = handheld::bindFunction(config, function, chord.button);
            config.profile = "custom";
            applyControls(config);
            std::string message = std::string(handheld::functionName(function)) + " = " + handheld::buttonName(chord.button);
            if (other != Function::Count) {
                message += std::string(" (") + handheld::functionName(other) + " MOVED TO " + handheld::buttonName(config.binding(other)) + ")";
            }
            showToast(message);
        }
    }
    else {
        Shortcut id = (Shortcut)captureShortcut;
        std::string problem = handheld::chordProblem(config, chord);
        if (!problem.empty()) {
            showToast(problem);
        }
        else {
            Shortcut replaced = Shortcut::Count;
            handheld::setShortcut(config, id, chord, &replaced);
            config.profile = "custom";
            applyControls(config);
            std::string message = std::string(handheld::shortcutName(id)) + " = " + handheld::chordName(chord);
            if (replaced != Shortcut::Count) { message += std::string(" (") + handheld::shortcutName(replaced) + " OFF)"; }
            showToast(message);
        }
    }
    captureFunction = captureShortcut = -1;
}

void HandheldUI::runShortcuts() {
    if (screen == Screen::ControllerTest) { return; }
    if (input.shortcut(Shortcut::Record)) { toggleRecording(); }
    if (input.shortcut(Shortcut::Mute)) { toggleMute(); }
    if (input.shortcut(Shortcut::Scan)) {
        if (scanner.running()) { stopScanner(); }
        else { startScan(handheld::ScanEngine::Task::Scan); }
    }
    if (input.shortcut(Shortcut::SeekUp)) { startScan(handheld::ScanEngine::Task::Seek, 1); }
    if (input.shortcut(Shortcut::SeekDown)) { startScan(handheld::ScanEngine::Task::Seek, -1); }
    if (input.shortcut(Shortcut::SaveMemory)) { saveCurrentAsBookmark("Memory"); }
    if (input.shortcut(Shortcut::SpectrumView) && handheldOnly) {
        spectrumOnly = !spectrumOnly;
        openScreen(Screen::Main, false);
    }
}

HandheldUI::Panel HandheldUI::controlsPanel() {
    handheld::ControlConfig config = input.controls();
    std::string name = config.profile;
    for (const handheld::ProfileInfo& profile : handheld::profiles()) {
        if (config.profile == profile.id) { name = profile.name; }
    }
    if (config.profile == "auto") { name = std::string("Auto (") + (detectedProfile.empty() ? "generic" : profileInUse().name) + ")"; }

    auto swap = [this](bool handheld::ControlConfig::*field, bool value) {
        handheld::ControlConfig next = input.controls();
        next.*field = value;
        applyControls(next);
    };
    Panel panel;
    panel.title = "CONTROLS";
    panel.items = {
        { "Profile", name, [this](int direction) { selectProfile(direction); }, [this]() { selectProfile(1); } },
        { "Swap A/B", config.swapAB ? "ON" : "OFF",
            [swap](int direction) { swap(&handheld::ControlConfig::swapAB, direction > 0); },
            [swap, config]() { swap(&handheld::ControlConfig::swapAB, !config.swapAB); } },
        { "Swap X/Y", config.swapXY ? "ON" : "OFF",
            [swap](int direction) { swap(&handheld::ControlConfig::swapXY, direction > 0); },
            [swap, config]() { swap(&handheld::ControlConfig::swapXY, !config.swapXY); } },
        { "Button mapping", "", {}, [this]() { openScreen(Screen::ButtonMapping); }, true },
        { "Shortcuts", "", {}, [this]() { openScreen(Screen::Shortcuts); }, true },
        { "Test controller", "", {}, [this]() { openScreen(Screen::ControllerTest); }, true },
        { "Reset defaults", "", {}, [this]() {
            resetControls();
            showToast("CONTROLS RESTORED TO DEFAULTS");
        } },
    };
    panel.note = "Hold L1 + R1 for 3 s to restore the default controls.";
    panel.hints = handheld::widgets::panelHints(!handheldOnly);
    return panel;
}

HandheldUI::Panel HandheldUI::mappingPanel() {
    handheld::ControlConfig config = input.controls();
    Panel panel;
    panel.title = "BUTTON MAPPING";
    for (int i = 0; i < handheld::FUNCTION_COUNT; ++i) {
        Function function = (Function)i;
        panel.items.push_back({ handheld::functionName(function), handheld::buttonDescription(config.binding(function), profileInUse()),
            {}, [this, i]() { startCapture(i, -1); } });
    }
    if (captureFunction >= 0) {
        handheld::Chord pressed = input.captureProgress();
        panel.note = std::string("PRESS A BUTTON FOR ") + handheld::functionName((Function)captureFunction) +
            (pressed.assigned() ? ": " + handheld::buttonDescription(pressed.button, profileInUse()) : " (5 s)");
    }
    panel.hints = { { buttonLabel(Function::Confirm), "CHANGE" }, { buttonLabel(Function::Back), "BACK" } };
    return panel;
}

HandheldUI::Panel HandheldUI::shortcutsPanel() {
    handheld::ControlConfig config = input.controls();
    Panel panel;
    panel.title = "SHORTCUTS";
    for (int i = 0; i < handheld::SHORTCUT_COUNT; ++i) {
        // Left clears, A records a new button or combination.
        panel.items.push_back({ handheld::shortcutName((Shortcut)i), handheld::chordName(config.shortcuts[i]),
            [this, i](int direction) {
                if (direction > 0) {
                    startCapture(-1, i);
                    return;
                }
                handheld::ControlConfig next = input.controls();
                handheld::setShortcut(next, (Shortcut)i, handheld::Chord());
                next.profile = "custom";
                applyControls(next);
            },
            [this, i]() { startCapture(-1, i); } });
    }
    if (captureShortcut >= 0) {
        handheld::Chord pressed = input.captureProgress();
        panel.note = std::string("PRESS THE BUTTON OR COMBINATION FOR ") + handheld::shortcutName((Shortcut)captureShortcut) +
            (pressed.assigned() ? ": " + handheld::chordName(pressed) : " (5 s)");
    }
    panel.hints = { { buttonLabel(Function::Confirm), "SET" }, { "LEFT", "OFF" }, { buttonLabel(Function::Back), "BACK" } };
    return panel;
}

HandheldUI::Panel HandheldUI::testPanel() {
    const handheld::ButtonSet& buttons = input.buttonState();
    handheld::ControlConfig config = input.controls();
    std::string pressed;
    std::string actions;
    for (int i = 0; i < handheld::BUTTON_COUNT; ++i) {
        if (!buttons[i]) { continue; }
        pressed += (pressed.empty() ? "" : " ") + handheld::buttonDescription((Button)i, profileInUse());
        Function function = handheld::functionAt(config, (Button)i);
        std::string action = function != Function::Count ? handheld::functionName(function)
            : i >= (int)Button::Up ? "Navigate" : "-";
        actions += (actions.empty() ? "" : ", ") + action;
    }
    char sticks[2][32];
    std::snprintf(sticks[0], sizeof(sticks[0]), "%+.2f %+.2f", input.stickAxis(0), input.stickAxis(1));
    std::snprintf(sticks[1], sizeof(sticks[1]), "%+.2f %+.2f", input.stickAxis(2), input.stickAxis(3));

    Panel panel;
    panel.title = "TEST CONTROLLER";
    panel.items = {
        { "Button", pressed.empty() ? "-" : pressed, {}, {} },
        { "Action", actions.empty() ? "-" : actions, {}, {} },
    };
    if (hasSticks) {
        panel.items.push_back({ "Left stick", sticks[0], {}, {} });
        panel.items.push_back({ "Right stick", sticks[1], {}, {} });
    }
    panel.items.push_back({ "Gamepad", input.connected() ? "NATIVE" : "KEYS ONLY", {}, {} });
    panel.note = "Press any button. Hold " + buttonLabel(Function::Back) + " or " + buttonLabel(Function::Menu) + " to leave.";
    panel.hints = {};
    return panel;
}

// ---------------------------------------------------------------------------
// Test script: "seconds:buttons[@held seconds];..." e.g.
// "5:select+y;65:select+y;70:quit". The first button goes down first, like a
// finger on a modifier.

void HandheldUI::loadScript() {
    const char* value = std::getenv("SDRPP_HANDHELD_SCRIPT");
    if (!value) { return; }
    static const std::pair<const char*, Button> NAMES[] = { { "a", Button::A }, { "b", Button::B }, { "x", Button::X },
        { "y", Button::Y }, { "l1", Button::L1 }, { "r1", Button::R1 }, { "l2", Button::L2 }, { "r2", Button::R2 },
        { "select", Button::Select }, { "start", Button::Start }, { "fn", Button::Guide }, { "l3", Button::L3 },
        { "r3", Button::R3 }, { "up", Button::Up }, { "down", Button::Down }, { "left", Button::Left }, { "right", Button::Right } };
    std::istringstream entries(value);
    std::string entry;
    while (std::getline(entries, entry, ';')) {
        size_t colon = entry.find(':');
        if (colon == std::string::npos) { continue; }
        double at = std::atof(entry.substr(0, colon).c_str());
        std::string keys = entry.substr(colon + 1);
        double held = 0.15;
        size_t sign = keys.find('@');
        if (sign != std::string::npos) {
            held = std::atof(keys.substr(sign + 1).c_str());
            keys.erase(sign);
        }
        if (keys == "quit") {
            script.push_back({ at, at + 1.0, {}, true });
            continue;
        }
        std::istringstream names(keys);
        std::string name;
        double delay = 0.0;
        handheld::ButtonSet buttons;
        while (std::getline(names, name, '+')) {
            for (const auto& [key, button] : NAMES) {
                if (name != key) { continue; }
                buttons.reset();
                buttons.set((size_t)button);
                script.push_back({ at + delay, at + delay + held, buttons, false });
                delay += 0.1;
                if (held < delay + 0.1) { held = delay + 0.1; }
            }
        }
    }
    flog::warn("Handheld input: running a test script of {0} steps", (int)script.size());
}

void HandheldUI::runScript() {
    if (script.empty()) { return; }
    double now = ImGui::GetTime();
    handheld::ButtonSet buttons;
    for (const ScriptStep& step : script) {
        if (now < step.from || now >= step.until) { continue; }
        if (step.quit) {
            backend::requestExit();
            continue;
        }
        buttons |= step.buttons;
    }
    input.setInjected(buttons);
}
