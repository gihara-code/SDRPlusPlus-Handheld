#include "handheld_ui.h"
#include "bands.h"

#include <backend.h>
#include <core.h>
#include <gui/gui.h>
#include <gui/style.h>
#include <signal_path/signal_path.h>
#include <interfaces/radio.h>
#include <utils/flog.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numeric>

using handheld::Action;
namespace widgets = handheld::widgets;

namespace {

constexpr double TUNING_STEPS[] = {
    1.0, 10.0, 50.0, 100.0, 500.0, 1000.0, 2500.0, 5000.0,
    6250.0, 8333.0, 10000.0, 12500.0, 25000.0, 50000.0, 100000.0,
    250000.0, 500000.0, 1000000.0
};

constexpr int TUNING_STEP_COUNT = sizeof(TUNING_STEPS) / sizeof(TUNING_STEPS[0]);

const char* MODE_NAMES[] = { "NFM", "WFM", "AM", "DSB", "USB", "CW", "LSB", "RAW" };

const char* FREQUENCY_MANAGER = "Frequency Manager";

// Moves to the neighbouring entry of TUNING_STEPS, starting from the entry
// nearest to an arbitrary value, so up/down always retrace the same values.
double nextTuningStep(double current, int direction) {
    int nearest = 0;
    for (int i = 1; i < TUNING_STEP_COUNT; ++i) {
        if (std::abs(TUNING_STEPS[i] - current) < std::abs(TUNING_STEPS[nearest] - current)) { nearest = i; }
    }
    return TUNING_STEPS[std::clamp(nearest + direction, 0, TUNING_STEP_COUNT - 1)];
}

int directionFromInput(const handheld::ControllerInput& input) {
    if (input.repeated(Action::Left)) { return -1; }
    if (input.repeated(Action::Right)) { return 1; }
    return 0;
}

void moveSelection(const handheld::ControllerInput& input, int& selection, int count) {
    if (count <= 0) { selection = 0; return; }
    if (input.repeated(Action::Up)) { selection = (selection + count - 1) % count; }
    if (input.repeated(Action::Down)) { selection = (selection + 1) % count; }
    selection = std::clamp(selection, 0, count - 1);
}

std::string onOff(bool value) {
    return value ? "ON" : "OFF";
}

std::string formatText(const char* format, ...) {
    char text[128];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    return text;
}

std::string modeName(int mode) {
    return MODE_NAMES[std::clamp(mode, 0, RADIO_IFACE_MODE_COUNT - 1)];
}

std::string gainText(const handheld::SourceControls& source) {
    if (!source.gainAvailable()) { return "N/A"; }
    if (source.agc()) { return "AUTO"; }
    return formatText("%.1f dB", source.gainDb());
}

// The radio snaps waterfall clicks to this interval. On bands whose channels
// sit off the step raster (FM 88.1, 88.3 MHz ...) it must divide the offset.
int snapInterval(double step, int band) {
    int snap = std::max(1, (int)step);
    if (band >= 0 && handheld::bands()[band].gridOffsetHz) { snap = std::gcd(snap, handheld::bands()[band].gridOffsetHz); }
    return snap;
}

std::vector<widgets::Hint> panelHints() {
    return { { "DPAD", "MOVE / CHANGE" }, { "A", "SELECT" }, { "B", "BACK" }, { "R2", "CLICK" }, { "START", "CLOSE" } };
}

}

// ---------------------------------------------------------------------------
// Lifecycle and settings

void HandheldUI::init() {
    loadSettings();
    if (core::args["handheld"].b()) { enabled = true; }
    if (core::args["desktop"].b()) { enabled = false; }
    // Focus is managed by ControllerInput. ImGui's own gamepad navigation
    // would claim L1/R1/L2/R2, which are volume and mouse buttons here.
    ImGui::GetIO().ConfigFlags &= ~(ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard);
    radio.setInterfaceName(gui::mainWindow.getSelectedVFO());
    sourceControls.refresh();
    if (radio.available()) { radio.setTuningStep(snapInterval(tuningStep, activeBand())); }
    // The radio and source modules restore their own saved state. Applying
    // the band here would discard manual gain and filter changes.

    // Development aid: open a screen directly, e.g. for layout screenshots.
    if (const char* start = std::getenv("SDRPP_HANDHELD_SCREEN")) {
        static const std::pair<const char*, Screen> names[] = {
            { "quick", Screen::Quick }, { "menu", Screen::Menu }, { "bands", Screen::Bands },
            { "radio", Screen::Radio }, { "memories", Screen::Memories }, { "presets", Screen::Memories }, { "scanner", Screen::Scanner }, { "source", Screen::Source },
            { "audio", Screen::Audio }, { "display", Screen::Display }, { "settings", Screen::Settings },
            { "exit", Screen::ExitConfirm }
        };
        for (const auto& [name, target] : names) {
            if (std::strcmp(start, name) == 0) { openScreen(target); }
        }
    }
    flog::info("Handheld UI: {0}", enabled ? "ON" : "OFF");
}

void HandheldUI::processInput() {
    float deltaTime = std::min(ImGui::GetIO().DeltaTime, 0.1f);
    input.update(deltaTime, deadzone, virtualMouseConfig, enabled);

    int gamepadState = input.connected() ? 1 : 0;
    if (gamepadState != loggedGamepadState) {
        loggedGamepadState = gamepadState;
        flog::info("Handheld input: native gamepad {0}", gamepadState ? "detected" : "not detected");
    }
    if (enabled && !gamepadHintShown && !input.connected() && ImGui::GetTime() > 3.0) {
        gamepadHintShown = true;
        showToast("NO NATIVE GAMEPAD - SEE README (FALLBACK CONTROLS)");
    }

    handleAudioButtons();

    if (input.longPressed(Action::Menu)) {
        setEnabled(!enabled);
        showToast(enabled ? "HANDHELD UI" : "DESKTOP UI - HOLD START TO RETURN");
    }
}

void HandheldUI::drawOverlay() {
    drawToast(widgets::makeLayout(fontScale));
    input.drawVirtualMouse(virtualMouseConfig);
}

void HandheldUI::loadSettings() {
    core::configManager.acquire();
    enabled = core::configManager.conf["handheldUI"];
    basicMode = core::configManager.conf["handheldBasicMode"];
    fontScale = core::configManager.conf["handheldFontScale"];
    deadzone = core::configManager.conf["handheldDeadzone"];
    tuneSensitivity = core::configManager.conf["handheldTuneSensitivity"];
    virtualMouseConfig.enabled = core::configManager.conf["handheldVirtualMouse"];
    virtualMouseConfig.sensitivity = core::configManager.conf["handheldMouseSensitivity"];
    virtualMouseConfig.deadzone = core::configManager.conf["handheldMouseDeadzone"];
    virtualMouseConfig.acceleration = core::configManager.conf["handheldMouseAcceleration"];
    virtualMouseConfig.cursorSize = core::configManager.conf["handheldCursorSize"];
    virtualMouseConfig.autoHide = core::configManager.conf["handheldAutoHideCursor"];
    showSpectrum = core::configManager.conf["handheldShowSpectrum"];
    showWaterfall = core::configManager.conf["handheldShowWaterfall"];
    showSMeter = core::configManager.conf["handheldShowSMeter"];
    showHints = core::configManager.conf["handheldShowHints"];
    tuningStep = core::configManager.conf["handheldStep"];
    std::string band = core::configManager.conf["handheldBand"];
    hfDirectSampling = core::configManager.conf["handheldHfDirectSampling"];
    scannerStart = core::configManager.conf["handheldScannerStart"];
    scannerEnd = core::configManager.conf["handheldScannerEnd"];
    scannerStep = core::configManager.conf["handheldScannerStep"];
    scannerDwellMs = core::configManager.conf["handheldScannerDwellMs"];
    scannerThreshold = core::configManager.conf["handheldScannerThreshold"];
    scannerMode = core::configManager.conf["handheldScannerMode"];
    desktopFFTHeight = core::configManager.conf["fftHeight"];
    desktopWaterfallVisible = core::configManager.conf["showWaterfall"];
    core::configManager.release();

    fontScale = std::clamp(fontScale, 0.75f, 1.5f);
    deadzone = std::clamp(deadzone, 0.05f, 0.5f);
    tuneSensitivity = std::clamp(tuneSensitivity, 0.25f, 4.0f);
    virtualMouseConfig.sensitivity = std::clamp(virtualMouseConfig.sensitivity, 0.25f, 3.0f);
    virtualMouseConfig.deadzone = std::clamp(virtualMouseConfig.deadzone, 0.05f, 0.5f);
    virtualMouseConfig.acceleration = std::clamp(virtualMouseConfig.acceleration, 0.5f, 2.5f);
    virtualMouseConfig.cursorSize = std::clamp(virtualMouseConfig.cursorSize, 0.6f, 2.0f);
    tuningStep = std::max(1.0, tuningStep);
    bandIndex = handheld::findBand(band);
    scannerMode = std::clamp(scannerMode, 0, RADIO_IFACE_MODE_COUNT - 1);
}

template <typename T>
void HandheldUI::saveSetting(const char* name, T value) {
    core::configManager.acquire();
    core::configManager.conf[name] = value;
    core::configManager.release(true);
}

void HandheldUI::setEnabled(bool value, bool persist) {
    if (persist) { saveSetting("handheldUI", value); }
    if (value == enabled) { return; }
    enabled = value;
    if (value) {
        // Remember the desktop layout so it can be restored on the way back.
        desktopFFTHeight = gui::waterfall.getFFTHeight();
        core::configManager.acquire();
        desktopWaterfallVisible = core::configManager.conf["showWaterfall"];
        core::configManager.release();
        screen = Screen::Main;
    }
    else {
        stopScanner();
        rememberBandFrequency();
        gui::waterfall.setFFTHeight(desktopFFTHeight);
        if (desktopWaterfallVisible) { gui::waterfall.showWaterfall(); }
        else { gui::waterfall.hideWaterfall(); }
        gui::mainWindow.lockWaterfallControls = false;
    }
    appliedFFTHeight = -1;
    waterfallVisibilityApplied = false;
}

// ---------------------------------------------------------------------------
// Receiver actions

std::string HandheldUI::audioStreamName() const {
    std::string stream = gui::mainWindow.getSelectedVFO();
    return stream.empty() ? "Radio" : stream;
}

void HandheldUI::changeVolume(int direction) {
    std::string stream = audioStreamName();
    if (!direction || !sigpath::sinkManager.streamExists(stream)) { return; }
    sigpath::sinkManager.setStreamVolume(stream, sigpath::sinkManager.getStreamVolume(stream) + direction * 0.05f);
    showToast(formatText("VOLUME %.0f%%", sigpath::sinkManager.getStreamVolume(stream) * 100.0f));
}

void HandheldUI::toggleMute() {
    std::string stream = audioStreamName();
    if (!sigpath::sinkManager.streamExists(stream)) { return; }
    bool muted = !sigpath::sinkManager.getStreamMuted(stream);
    sigpath::sinkManager.setStreamMuted(stream, muted);
    showToast(muted ? "MUTED" : "AUDIO ON");
}

void HandheldUI::handleAudioButtons() {
    changeVolume((input.repeated(Action::VolumeUp) ? 1 : 0) - (input.repeated(Action::VolumeDown) ? 1 : 0));
    if (input.pressed(Action::Mute)) { toggleMute(); }
}

void HandheldUI::showToast(const std::string& message) {
    toast = message;
    toastUntil = ImGui::GetTime() + 1.5;
}

void HandheldUI::tuneSteps(int count) {
    if (!count) { return; }
    // Stay on the band's channel grid, e.g. FM 88.1, 88.3 MHz on 200 kHz steps.
    double offset = 0.0;
    int band = activeBand();
    if (band >= 0 && (int)tuningStep == handheld::bands()[band].stepHz) { offset = handheld::bands()[band].gridOffsetHz; }
    gui::mainWindow.tuneTo(handheld::stepFrequency(gui::mainWindow.getTunedFrequency(), tuningStep, offset, count));
}

void HandheldUI::setTunerAgc(bool value) {
    sourceControls.setAgc(value);
    showToast(sourceControls.agc() ? "GAIN AUTO" : "GAIN MANUAL");
}

void HandheldUI::changeGain(int direction) {
    if (!direction || sourceControls.agc()) { return; }
    sourceControls.changeGain(direction);
    showToast(formatText("GAIN %.1f dB", sourceControls.gainDb()));
}

void HandheldUI::changeStep(int direction) {
    if (!direction) { return; }
    tuningStep = nextTuningStep(tuningStep, direction);
    radio.setTuningStep(snapInterval(tuningStep, activeBand()));
    saveSetting("handheldStep", tuningStep);
    showToast("STEP " + widgets::formatBandwidth(tuningStep));
}

void HandheldUI::changeMode(int direction) {
    if (!direction || !radio.available()) { return; }
    int value = (radio.mode() + direction + RADIO_IFACE_MODE_COUNT) % RADIO_IFACE_MODE_COUNT;
    radio.setMode(value);
    tuningStep = std::max(1, radio.tuningStep());
    saveSetting("handheldStep", tuningStep);
    showToast("MODE " + radio.modeName());
}

void HandheldUI::changeBandwidth(int direction, bool wrap) {
    if (!direction || !radio.available()) { return; }
    std::vector<float> presets = radio.bandwidthPresets();
    if (presets.empty()) { return; }
    float current = radio.bandwidth();
    int nearest = 0;
    for (int i = 1; i < (int)presets.size(); ++i) {
        if (std::abs(presets[i] - current) < std::abs(presets[nearest] - current)) { nearest = i; }
    }
    int count = (int)presets.size();
    nearest = wrap ? (nearest + direction + count) % count : std::clamp(nearest + direction, 0, count - 1);
    radio.setBandwidth(presets[nearest]);
    showToast("BW " + widgets::formatBandwidth(radio.bandwidth()));
}

int HandheldUI::activeBand() const {
    const auto& list = handheld::bands();
    if (bandIndex < 0 || bandIndex >= (int)list.size()) { return -1; }
    return list[bandIndex].contains(gui::mainWindow.getTunedFrequency()) ? bandIndex : -1;
}

std::string HandheldUI::bandName() const {
    int band = activeBand();
    return band < 0 ? "NO BAND" : handheld::bands()[band].shortName;
}

void HandheldUI::rememberBandFrequency() {
    int band = activeBand();
    if (band < 0) { return; }
    core::configManager.acquire();
    core::configManager.conf["handheldBandFrequencies"][handheld::bands()[band].shortName] = gui::mainWindow.getTunedFrequency();
    core::configManager.release(true);
}

void HandheldUI::applyBand(int index) {
    const auto& list = handheld::bands();
    if (index < 0 || index >= (int)list.size()) { return; }
    rememberBandFrequency();
    const handheld::Band& band = list[index];
    bandIndex = index;
    bandGroupChoice[band.group] = index;
    saveSetting("handheldBand", band.shortName);

    // Mode first: switching demodulator reloads its own saved settings.
    if (radio.available()) {
        radio.setMode(band.mode);
        if (band.deemphasisUs >= 0) { radio.setDeemphasis(band.deemphasisUs); }
        if (band.mode == RADIO_IFACE_MODE_WFM) { radio.setStereo(band.stereo); }
        radio.setBandwidth(band.bandwidthHz);
    }
    tuningStep = band.stepHz;
    saveSetting("handheldStep", tuningStep);
    radio.setTuningStep(snapInterval(tuningStep, index));
    if (sourceControls.available()) {
        sourceControls.setAgc(band.tunerAgc);
        int directSampling = (band.hf && hfDirectSampling) ? 2 : 0;
        if (sourceControls.directSampling() != directSampling) { sourceControls.setDirectSampling(directSampling); }
    }

    // Return to where the band was last listened to.
    double frequency = band.defaultHz;
    core::configManager.acquire();
    auto& saved = core::configManager.conf["handheldBandFrequencies"];
    if (saved.is_object() && saved.contains(band.shortName) && saved[band.shortName].is_number()) {
        double last = saved[band.shortName];
        if (band.contains(last)) { frequency = last; }
    }
    core::configManager.release();
    gui::mainWindow.tuneTo(frequency);
    showToast("BAND " + band.shortName);
}

void HandheldUI::updateReceiverState(float deltaTime) {
    if (input.repeated(Action::Left)) { tuneSteps(-1); }
    if (input.repeated(Action::Right)) { tuneSteps(1); }
    if (input.repeated(Action::Up)) { changeStep(1); }
    if (input.repeated(Action::Down)) { changeStep(-1); }
    if (input.repeated(Action::StepDown)) { changeStep(-1); }
    if (input.repeated(Action::StepUp)) { changeStep(1); }
    if (input.pressed(Action::Alt)) { changeBandwidth(1, true); }
    if (input.pressed(Action::Favorite)) { openScreen(Screen::Memories); }
    if (input.pressed(Action::Confirm)) { openScreen(Screen::Quick); }
    if (input.tapped(Action::Menu)) { openScreen(Screen::Menu); }

    // The left stick accelerates through tuning steps without blocking the DSP.
    float axis = input.tuneAxis();
    if (axis != 0.0f) {
        analogTuneAccumulator += axis * deltaTime * (5.0 + 22.0 * std::abs(axis)) * tuneSensitivity;
        int wholeSteps = (int)analogTuneAccumulator;
        if (wholeSteps) {
            tuneSteps(wholeSteps);
            analogTuneAccumulator -= wholeSteps;
        }
    }
    else { analogTuneAccumulator = 0.0; }
}

// ---------------------------------------------------------------------------
// Scanner

void HandheldUI::startScanner() {
    scannerRunning = true;
    scannerHolding = false;
    scannerArmed = true;
    radio.setMode(scannerMode);
    gui::mainWindow.tuneTo(scannerStart);
    scannerNextAt = ImGui::GetTime() + scannerDwellMs / 1000.0;
    showToast("SCAN STARTED");
}

void HandheldUI::stopScanner() {
    if (!scannerRunning) { return; }
    scannerRunning = false;
    scannerHolding = false;
    showToast("SCAN STOPPED");
}

void HandheldUI::toggleScannerHold() {
    if (scannerHolding) {
        // Leave the held station immediately; re-checking it first
        // would hold on the same signal again.
        scannerHolding = false;
        scannerArmed = false;
        scannerAdvance();
        showToast("SCAN RESUMED");
    }
    else {
        scannerHolding = true;
        showToast("SCAN HOLD");
    }
}

void HandheldUI::scannerAdvance() {
    double next = gui::mainWindow.getTunedFrequency() + scannerStep;
    if (next > scannerEnd) { next = scannerStart; }
    gui::mainWindow.tuneTo(next);
    scannerNextAt = ImGui::GetTime() + scannerDwellMs / 1000.0;
}

void HandheldUI::updateScanner() {
    if (!scannerRunning || scannerHolding || ImGui::GetTime() < scannerNextAt) { return; }
    bool signal = gui::waterfall.selectedVFOSNR >= scannerThreshold;
    if (signal && scannerArmed) {
        scannerHolding = true;
        showToast("SIGNAL FOUND");
    }
    else {
        if (!signal) { scannerArmed = true; }
        scannerAdvance();
    }
}

void HandheldUI::saveCurrentAsBookmark(const char* prefix) {
    if (!core::modComManager.interfaceExists(FREQUENCY_MANAGER)) {
        showToast("FREQUENCY MANAGER NOT AVAILABLE");
        return;
    }
    FrequencyManagerBookmark bookmark;
    bookmark.listName = "General";
    bookmark.frequency = gui::mainWindow.getTunedFrequency();
    bookmark.bandwidth = radio.bandwidth();
    bookmark.mode = radio.mode();
    int band = activeBand();
    std::string name = band >= 0 ? handheld::bands()[band].shortName : std::string(prefix);
    // kHz below 30 MHz, as on shortwave receivers. Saving the same frequency
    // again updates that memory instead of adding a duplicate.
    long long hz = std::llround(bookmark.frequency);
    bool whole = hz % 1000 == 0;
    if (hz < 30000000) { bookmark.name = formatText(whole ? "%s %.0f kHz" : "%s %.3f kHz", name.c_str(), hz / 1000.0); }
    else { bookmark.name = formatText(whole ? "%s %.3f MHz" : "%s %.6f MHz", name.c_str(), hz / 1000000.0); }
    core::modComManager.callInterface(FREQUENCY_MANAGER, FREQUENCY_MANAGER_IFACE_ADD_BOOKMARK, &bookmark, nullptr);
    refreshBookmarks();
    showToast("SAVED " + widgets::formatFrequency(bookmark.frequency));
}

// ---------------------------------------------------------------------------
// Memories

void HandheldUI::refreshBookmarks() {
    bookmarks.clear();
    bookmarksAvailable = core::modComManager.interfaceExists(FREQUENCY_MANAGER) &&
        core::modComManager.getModuleName(FREQUENCY_MANAGER) == "frequency_manager";
    if (bookmarksAvailable) {
        core::modComManager.callInterface(FREQUENCY_MANAGER, FREQUENCY_MANAGER_IFACE_GET_BOOKMARKS, nullptr, &bookmarks);
    }
}

void HandheldUI::tuneMemory(int index) {
    if (!bookmarksAvailable || index < 0 || index >= (int)bookmarks.size()) { return; }
    core::modComManager.callInterface(FREQUENCY_MANAGER, FREQUENCY_MANAGER_IFACE_APPLY_BOOKMARK, &bookmarks[index], nullptr);
    gui::mainWindow.tuneTo(bookmarks[index].frequency);
    showToast("MEMORY " + bookmarks[index].name);
}

// ---------------------------------------------------------------------------
// Navigation

int& HandheldUI::selection() {
    return selections[(size_t)screen];
}

void HandheldUI::openScreen(Screen next, bool forward) {
    // In this version the scanner runs while its panel is open.
    if (screen == Screen::Scanner && next != Screen::Scanner) { stopScanner(); }
    if (forward && next != screen) {
        backTargets[(size_t)next] = screen;
        selections[(size_t)next] = 0;
    }
    if (next == Screen::Memories) {
        refreshBookmarks();
        pendingRemoveIndex = -1;
    }
    screen = next;
    scrollToSelection = true;
}

void HandheldUI::goBack() {
    openScreen(screen == Screen::Main ? Screen::Main : backTargets[(size_t)screen], false);
}

bool HandheldUI::handleScreenKeys() {
    if (screen == Screen::Memories) {
        if (input.pressed(Action::Favorite)) { saveCurrentAsBookmark("Memory"); }
        if (input.pressed(Action::Alt) && bookmarksAvailable && !bookmarks.empty()) {
            int& selected = selection();
            selected = std::clamp(selected, 0, (int)bookmarks.size() - 1);
            // Deleting takes a second press on the same row within 2.5 s.
            double now = ImGui::GetTime();
            if (pendingRemoveIndex != selected || now > pendingRemoveUntil) {
                pendingRemoveIndex = selected;
                pendingRemoveUntil = now + 2.5;
                showToast("PRESS X AGAIN TO DELETE " + bookmarks[selected].name);
                return false;
            }
            pendingRemoveIndex = -1;
            FrequencyManagerBookmark removed = bookmarks[selected];
            core::modComManager.callInterface(FREQUENCY_MANAGER, FREQUENCY_MANAGER_IFACE_REMOVE_BOOKMARK, &removed, nullptr);
            refreshBookmarks();
            selected = std::clamp(selected, 0, std::max(0, (int)bookmarks.size() - 1));
            showToast("REMOVED " + removed.name);
        }
    }
    else if (screen == Screen::Scanner) {
        if (input.pressed(Action::Alt) && scannerRunning) { saveCurrentAsBookmark("Scan"); }
        if (input.pressed(Action::Back) && scannerRunning) {
            stopScanner();
            return true;
        }
    }
    return false;
}

void HandheldUI::handlePanelInput(const Panel& panel) {
    int count = (int)panel.items.size();
    int& selected = selection();
    int before = selected;
    moveSelection(input, selected, count);
    if (selected != before) { scrollToSelection = true; }
    if (count == 0) { return; }

    const MenuItem& item = panel.items[selected];
    int direction = directionFromInput(input);
    if (direction && item.adjust) { item.adjust(direction); }
    if (input.pressed(Action::Confirm)) {
        if (item.activate) { item.activate(); }
        else if (item.adjust) { item.adjust(1); }
    }
}

// ---------------------------------------------------------------------------
// Panel models

HandheldUI::Panel HandheldUI::buildPanel() {
    switch (screen) {
        case Screen::Quick: return radioPanel("QUICK RADIO");
        case Screen::Menu: return menuPanel();
        case Screen::Bands: return bandsPanel();
        case Screen::Radio: return radioPanel("RADIO");
        case Screen::Memories: return memoriesPanel();
        case Screen::Scanner: return scannerPanel();
        case Screen::Source: return sourcePanel();
        case Screen::Audio: return audioPanel();
        case Screen::Display: return displayPanel();
        case Screen::Settings: return settingsPanel();
        case Screen::ExitConfirm: return exitPanel();
        default: return Panel();
    }
}

HandheldUI::Panel HandheldUI::menuPanel() {
    auto open = [this](Screen target) { return [this, target]() { openScreen(target); }; };
    bool playing = gui::mainWindow.isPlaying();
    Panel panel;
    panel.title = "SDR++ HANDHELD";
    panel.items = {
        { "Bands", bandName(), {}, open(Screen::Bands), true },
        { "Radio", radio.available() ? radio.modeName() : "", {}, open(Screen::Radio), true },
        { "Memories", "", {}, open(Screen::Memories), true },
        { "Scanner", scannerRunning ? "ON" : "", {}, open(Screen::Scanner), true },
        { "Source", sigpath::sourceManager.getSelectedSourceName(), {}, open(Screen::Source), true },
        { "Audio", "", {}, open(Screen::Audio), true },
        { "Display", "", {}, open(Screen::Display), true },
        { "Settings", "", {}, open(Screen::Settings), true },
        { "Receiver", playing ? "STOP" : "START", {}, [this]() {
            gui::mainWindow.setPlayState(!gui::mainWindow.isPlaying());
            showToast(gui::mainWindow.isPlaying() ? "RECEIVER STARTED" : "RECEIVER STOPPED");
        } },
        { "Desktop UI", "SWITCH", {}, [this]() {
            setEnabled(false);
            showToast("DESKTOP UI - HOLD START TO RETURN");
        } },
        { "Exit", "", {}, open(Screen::ExitConfirm), true },
    };
    panel.hints = panelHints();
    return panel;
}

HandheldUI::Panel HandheldUI::radioPanel(const char* title) {
    Panel panel;
    panel.title = title;
    // Applying a band retunes and may toggle direct sampling, so it is only
    // done by an explicit choice in the Bands menu, never while scrolling.
    panel.items.push_back({ "Band", bandName(), {}, [this]() { openScreen(Screen::Bands); }, true });
    panel.items.push_back({ "Demodulation", radio.available() ? radio.modeName() : "N/A",
        [this](int direction) { changeMode(direction); }, {} });
    panel.items.push_back({ "Tuning step", widgets::formatBandwidth(tuningStep),
        [this](int direction) { changeStep(direction); }, {} });
    panel.items.push_back({ "Filter bandwidth", widgets::formatBandwidth(radio.bandwidth()),
        [this](int direction) { changeBandwidth(direction); }, {} });
    if (radio.available() && radio.mode() == RADIO_IFACE_MODE_WFM) {
        panel.items.push_back({ "Stereo", onOff(radio.stereo()),
            [this](int direction) { radio.setStereo(direction > 0); },
            [this]() { radio.setStereo(!radio.stereo()); } });
        int deemphasis = radio.deemphasis();
        panel.items.push_back({ "De-emphasis", deemphasis ? formatText("%d us", deemphasis) : "OFF",
            [this](int direction) {
                // Brazil and the Americas use 75 us, Europe 50 us.
                static const int values[] = { 0, 50, 75 };
                int current = 0;
                for (int i = 0; i < 3; ++i) { if (values[i] == radio.deemphasis()) { current = i; } }
                radio.setDeemphasis(values[std::clamp(current + direction, 0, 2)]);
            }, {} });
    }
    if (!basicMode) {
        panel.items.push_back({ "Squelch", onOff(radio.squelchEnabled()),
            [this](int direction) { radio.setSquelchEnabled(direction > 0); },
            [this]() { radio.setSquelchEnabled(!radio.squelchEnabled()); } });
        panel.items.push_back({ "Squelch level", formatText("%.0f dB", radio.squelchLevel()),
            [this](int direction) { radio.setSquelchLevel(std::clamp(radio.squelchLevel() + direction * 2.0f, -100.0f, 0.0f)); }, {} });
        if (sourceControls.available()) {
            panel.items.push_back({ "Tuner AGC", onOff(sourceControls.agc()),
                [this](int direction) { setTunerAgc(direction > 0); },
                [this]() { setTunerAgc(!sourceControls.agc()); } });
            panel.items.push_back({ "RF gain", gainText(sourceControls),
                [this](int direction) { changeGain(direction); }, {} });
        }
    }
    panel.hints = panelHints();
    return panel;
}

HandheldUI::Panel HandheldUI::bandsPanel() {
    const auto& list = handheld::bands();
    Panel panel;
    panel.title = "BANDS";
    std::vector<std::string> groups;
    for (const handheld::Band& band : list) {
        if (std::find(groups.begin(), groups.end(), band.group) == groups.end()) { groups.push_back(band.group); }
    }
    for (const std::string& group : groups) {
        std::vector<int> members;
        for (int i = 0; i < (int)list.size(); ++i) {
            if (list[i].group == group) { members.push_back(i); }
        }
        // Groups with several bands (shortwave, amateur) choose one with left/right.
        int& choice = bandGroupChoice[group];
        if (std::find(members.begin(), members.end(), choice) == members.end()) {
            bool current = std::find(members.begin(), members.end(), bandIndex) != members.end();
            choice = current ? bandIndex : members.front();
        }
        int listening = activeBand();
        bool active = std::find(members.begin(), members.end(), listening) != members.end();
        std::function<void(int)> adjust;
        if (members.size() > 1) {
            adjust = [this, group, members](int direction) {
                int& selected = bandGroupChoice[group];
                int position = (int)(std::find(members.begin(), members.end(), selected) - members.begin());
                position = (position + direction + (int)members.size()) % (int)members.size();
                selected = members[position];
            };
        }
        panel.items.push_back({ (active ? "\xC2\xBB " : "") + group, list[choice].label, adjust, [this, group]() {
            applyBand(bandGroupChoice[group]);
            openScreen(Screen::Main, false);
        } });
    }
    panel.hints = { { "A", "LISTEN" }, { "DPAD", "CHOOSE" }, { "B", "BACK" }, { "START", "CLOSE" } };
    return panel;
}

HandheldUI::Panel HandheldUI::memoriesPanel() {
    Panel panel;
    panel.title = "MEMORIES";
    if (!bookmarksAvailable) { panel.emptyText = "Frequency Manager is not available."; }
    else if (bookmarks.empty()) { panel.emptyText = "No memories yet. Press Y to save the current station."; }
    bool deleting = pendingRemoveIndex >= 0 && ImGui::GetTime() <= pendingRemoveUntil;
    for (int i = 0; i < (int)bookmarks.size(); ++i) {
        std::string value = (deleting && i == pendingRemoveIndex) ? "X TO DELETE" : widgets::formatFrequency(bookmarks[i].frequency);
        panel.items.push_back({ bookmarks[i].name, value, {}, [this, i]() { tuneMemory(i); } });
    }
    panel.hints = { { "A", "TUNE" }, { "Y", "SAVE" }, { "X X", "DELETE" }, { "B", "BACK" }, { "START", "CLOSE" } };
    return panel;
}

HandheldUI::Panel HandheldUI::scannerPanel() {
    Panel panel;
    panel.title = "SCANNER";
    std::string state = scannerRunning ? (scannerHolding ? "HOLD" : "SCANNING") : "STOPPED";
    panel.items = {
        { "State", state, {}, [this]() {
            if (scannerRunning) { toggleScannerHold(); }
            else { startScanner(); }
        } },
        { "Start", widgets::formatFrequency(scannerStart), [this](int direction) {
            scannerStart = std::max(0.0, scannerStart + direction * scannerStep);
            saveSetting("handheldScannerStart", scannerStart);
            // Keep the range valid: raising Start past End drags End along.
            if (scannerEnd < scannerStart) {
                scannerEnd = scannerStart;
                saveSetting("handheldScannerEnd", scannerEnd);
            }
        }, {} },
        { "End", widgets::formatFrequency(scannerEnd), [this](int direction) {
            scannerEnd = std::max(scannerStart, scannerEnd + direction * scannerStep);
            saveSetting("handheldScannerEnd", scannerEnd);
        }, {} },
        { "Step", widgets::formatBandwidth(scannerStep), [this](int direction) {
            scannerStep = nextTuningStep(scannerStep, direction);
            saveSetting("handheldScannerStep", scannerStep);
        }, {} },
        { "Mode", modeName(scannerMode), [this](int direction) {
            scannerMode = (scannerMode + direction + RADIO_IFACE_MODE_COUNT) % RADIO_IFACE_MODE_COUNT;
            saveSetting("handheldScannerMode", scannerMode);
        }, {} },
        { "Dwell", formatText("%d ms", scannerDwellMs), [this](int direction) {
            scannerDwellMs = std::clamp(scannerDwellMs + direction * 20, 40, 2000);
            saveSetting("handheldScannerDwellMs", scannerDwellMs);
        }, {} },
        { "Threshold", formatText("%.0f dB SNR", scannerThreshold), [this](int direction) {
            scannerThreshold = std::clamp(scannerThreshold + direction, -20.0f, 80.0f);
            saveSetting("handheldScannerThreshold", scannerThreshold);
        }, {} },
    };
    if (scannerRunning) { panel.hints = { { "A", "HOLD / RESUME" }, { "X", "SAVE" }, { "B", "STOP" } }; }
    else { panel.hints = { { "A", "START" }, { "DPAD", "CHANGE" }, { "B", "BACK" }, { "START", "CLOSE" } }; }
    return panel;
}

HandheldUI::Panel HandheldUI::sourcePanel() {
    Panel panel;
    panel.title = "SOURCE";
    std::string current = sigpath::sourceManager.getSelectedSourceName();
    for (const std::string& name : sigpath::sourceManager.getSourceNames()) {
        panel.items.push_back({ name, name == current ? "ACTIVE" : "", {}, [this, name]() {
            if (gui::mainWindow.isPlaying()) {
                showToast("STOP RECEIVER TO CHANGE SOURCE");
                return;
            }
            sigpath::sourceManager.selectSource(name);
            saveSetting("source", name);
            showToast("SOURCE " + name);
        } });
    }
    if (panel.items.empty()) { panel.emptyText = "No source module is available."; }
    if (sourceControls.available()) {
        // Generic dongles reach HF only through direct sampling; the V4 does not need it.
        auto setHfInput = [this](bool direct) {
            hfDirectSampling = direct;
            saveSetting("handheldHfDirectSampling", hfDirectSampling);
            int band = activeBand();
            if (band >= 0 && handheld::bands()[band].hf) { sourceControls.setDirectSampling(direct ? 2 : 0); }
        };
        panel.items.push_back({ "HF input", hfDirectSampling ? "DIRECT Q" : "NATIVE (V4)",
            [setHfInput](int direction) { setHfInput(direction > 0); },
            [this, setHfInput]() { setHfInput(!hfDirectSampling); } });
    }
    if (!basicMode && sourceControls.available()) {
        double rate = sourceControls.sampleRate();
        std::string rateText = rate >= 1000000.0 ? formatText("%.3f MS/s", rate / 1000000.0) : formatText("%.0f kS/s", rate / 1000.0);
        panel.items.push_back({ "Sample rate", rateText, [this](int direction) {
            if (gui::mainWindow.isPlaying()) { showToast("STOP RECEIVER TO CHANGE SAMPLE RATE"); }
            else { sourceControls.changeSampleRate(direction); }
        }, {} });
        panel.items.push_back({ "Tuner AGC", onOff(sourceControls.agc()),
            [this](int direction) { setTunerAgc(direction > 0); },
            [this]() { setTunerAgc(!sourceControls.agc()); } });
        panel.items.push_back({ "RF gain", gainText(sourceControls),
            [this](int direction) { changeGain(direction); }, {} });
    }
    panel.hints = panelHints();
    return panel;
}

HandheldUI::Panel HandheldUI::audioPanel() {
    Panel panel;
    panel.title = "AUDIO";
    std::string stream = audioStreamName();
    bool available = sigpath::sinkManager.streamExists(stream);
    panel.items = {
        { "Volume", available ? formatText("%.0f%%", sigpath::sinkManager.getStreamVolume(stream) * 100.0f) : "N/A",
            [this](int direction) { changeVolume(direction); }, {} },
        { "Mute", available ? onOff(sigpath::sinkManager.getStreamMuted(stream)) : "N/A",
            {}, [this]() { toggleMute(); } },
    };
    panel.hints = panelHints();
    return panel;
}

HandheldUI::Panel HandheldUI::displayPanel() {
    // Each row toggles with A and sets OFF/ON with left/right.
    auto toggle = [this](const char* label, bool& value, const char* key) {
        return MenuItem{ label, onOff(value),
            [this, &value, key](int direction) { value = direction > 0; saveSetting(key, value); },
            [this, &value, key]() { value = !value; saveSetting(key, value); } };
    };
    Panel panel;
    panel.title = "DISPLAY";
    panel.items = {
        toggle("Spectrum", showSpectrum, "handheldShowSpectrum"),
        toggle("Waterfall", showWaterfall, "handheldShowWaterfall"),
        toggle("SNR meter", showSMeter, "handheldShowSMeter"),
        toggle("Button hints", showHints, "handheldShowHints"),
    };
    panel.hints = panelHints();
    return panel;
}

HandheldUI::Panel HandheldUI::settingsPanel() {
    auto toggle = [this](const char* label, bool& value, const char* key) {
        return MenuItem{ label, onOff(value),
            [this, &value, key](int direction) { value = direction > 0; saveSetting(key, value); },
            [this, &value, key]() { value = !value; saveSetting(key, value); } };
    };
    auto number = [this](const char* label, std::string text, float& value, float step, float min, float max, const char* key) {
        return MenuItem{ label, text, [this, &value, step, min, max, key](int direction) {
            value = std::clamp(value + direction * step, min, max);
            saveSetting(key, value);
        }, {} };
    };
    Panel panel;
    panel.title = "SETTINGS";
    handheld::VirtualMouseConfig& mouse = virtualMouseConfig;
    panel.items = {
        { "Menu detail", basicMode ? "BASIC" : "ADVANCED",
            [this](int direction) { basicMode = direction < 0; saveSetting("handheldBasicMode", basicMode); },
            [this]() { basicMode = !basicMode; saveSetting("handheldBasicMode", basicMode); } },
        number("UI scale", formatText("%.0f%%", fontScale * 100.0f), fontScale, 0.05f, 0.75f, 1.5f, "handheldFontScale"),
        number("Stick deadzone", formatText("%.0f%%", deadzone * 100.0f), deadzone, 0.02f, 0.05f, 0.5f, "handheldDeadzone"),
        number("Tune sensitivity", formatText("%.2fx", tuneSensitivity), tuneSensitivity, 0.25f, 0.25f, 4.0f, "handheldTuneSensitivity"),
        toggle("Virtual mouse", mouse.enabled, "handheldVirtualMouse"),
        number("Mouse sensitivity", formatText("%.2fx", mouse.sensitivity), mouse.sensitivity, 0.1f, 0.25f, 3.0f, "handheldMouseSensitivity"),
        number("Mouse deadzone", formatText("%.0f%%", mouse.deadzone * 100.0f), mouse.deadzone, 0.02f, 0.05f, 0.5f, "handheldMouseDeadzone"),
        number("Mouse acceleration", formatText("%.2fx", mouse.acceleration), mouse.acceleration, 0.1f, 0.5f, 2.5f, "handheldMouseAcceleration"),
        number("Cursor size", formatText("%.2fx", mouse.cursorSize), mouse.cursorSize, 0.1f, 0.6f, 2.0f, "handheldCursorSize"),
        toggle("Auto-hide cursor", mouse.autoHide, "handheldAutoHideCursor"),
        { "Desktop UI (or hold START)", "SWITCH", {}, [this]() {
            setEnabled(false);
            showToast("DESKTOP UI - HOLD START TO RETURN");
        } },
    };
    panel.hints = panelHints();
    return panel;
}

HandheldUI::Panel HandheldUI::exitPanel() {
    Panel panel;
    panel.title = "EXIT SDR++?";
    panel.items = {
        { "Keep listening", "CANCEL", {}, [this]() { goBack(); } },
        { "Close application", "EXIT", {}, [this]() {
            rememberBandFrequency();
            gui::mainWindow.setPlayState(false);
            backend::requestExit();
        } },
    };
    panel.hints = { { "A", "SELECT" }, { "B", "CANCEL" } };
    return panel;
}

std::vector<widgets::Hint> HandheldUI::mainHints() const {
    return { { "A", "QUICK" }, { "X", "FILTER" }, { "Y", "MEMORIES" }, { "L1 L2", "VOLUME" },
        { "START", "MENU" }, { "HOLD START", "DESKTOP" } };
}

// ---------------------------------------------------------------------------
// Drawing

void HandheldUI::draw() {
    float deltaTime = std::min(ImGui::GetIO().DeltaTime, 0.1f);
    radio.setInterfaceName(gui::mainWindow.getSelectedVFO());
    sourceControls.refresh();
    updateScanner();

    // Input for the screen that was visible when the frame started. A screen
    // opened by this frame's button press must not see the same press.
    Screen frameScreen = screen;
    if (screen == Screen::Main) {
        updateReceiverState(deltaTime);
    }
    else {
        analogTuneAccumulator = 0.0;
        Panel panel = buildPanel();
        bool backConsumed = handleScreenKeys();
        if (screen == frameScreen) { handlePanelInput(panel); }
        if (screen == frameScreen && !backConsumed && input.pressed(Action::Back)) { goBack(); }
        if (screen == frameScreen && input.tapped(Action::Menu)) { openScreen(Screen::Main, false); }
    }
    if (!enabled) { return; }

    widgets::Layout layout = widgets::makeLayout(fontScale);
    bool panelOpen = screen != Screen::Main;
    Panel panel;
    if (panelOpen) { panel = buildPanel(); }

    // The spectrum only takes mouse input when no panel covers it and the
    // cursor is in use; in focus mode the D-pad belongs to the menus.
    gui::mainWindow.lockWaterfallControls = panelOpen || input.inputMode() == handheld::InputMode::GamepadNavigation;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("Handheld UI", nullptr,
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    drawMainView(layout, panelOpen, panelOpen ? panel.hints : mainHints());
    ImGui::End();
    ImGui::PopStyleVar(3);

    if (panelOpen) { drawPanel(layout, panel); }
    drawOverlay();
}

void HandheldUI::drawMainView(const widgets::Layout& layout, bool panelOpen, const std::vector<widgets::Hint>& hints) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImVec2 display = layout.display;
    float margin = layout.px(10.0f);
    float gap = layout.px(6.0f);
    float topHeight = layout.topBarHeight();
    float hintsHeight = showHints ? layout.hintsHeight() : 0.0f;
    // With a panel open, the readouts stay centred in the visible area.
    float contentRight = panelOpen ? display.x - layout.panelWidth() - layout.px(20.0f) : display.x;

    drawTopBar(layout, ImVec2(0.0f, 0.0f), ImVec2(display.x, topHeight));

    float y = topHeight + gap;
    float frequencyHeight = layout.px(96.0f);
    widgets::drawFrequency(draw, layout, ImVec2(margin, y), ImVec2(contentRight - margin, y + frequencyHeight),
        gui::mainWindow.getTunedFrequency());
    y += frequencyHeight;

    float infoHeight = layout.px(40.0f);
    drawInfoRow(layout, ImVec2(margin, y), ImVec2(contentRight - margin, y + infoHeight));
    y += infoHeight + gap;

    float bottom = display.y - (showHints ? hintsHeight + gap : margin);
    drawSpectrum(layout, ImVec2(margin, y), ImVec2(display.x - margin, bottom));

    if (showHints) {
        widgets::hintsBar(draw, layout, ImVec2(0.0f, display.y - hintsHeight), display, hints);
    }
}

void HandheldUI::drawTopBar(const widgets::Layout& layout, ImVec2 min, ImVec2 max) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(min, max, widgets::COLOR_BAR);
    draw->AddLine(ImVec2(min.x, max.y), max, IM_COL32(45, 55, 66, 255), std::max(1.0f, layout.px(1.0f)));

    float height = max.y - min.y;
    float chipHeight = height - layout.px(14.0f);
    float chipY = min.y + (height - chipHeight) * 0.5f;
    const widgets::TextStyle& text = layout.body;
    float textY = min.y + (height - text.size) * 0.5f;

    // Right side first, so the left side knows where to stop.
    float right = max.x - layout.px(14.0f);
    std::string stream = audioStreamName();
    bool audio = sigpath::sinkManager.streamExists(stream);
    bool muted = audio && sigpath::sinkManager.getStreamMuted(stream);
    std::string volume = !audio ? "NO AUDIO" : (muted ? "MUTE" : formatText("VOL %.0f%%", sigpath::sinkManager.getStreamVolume(stream) * 100.0f));
    float volumeWidth = widgets::textSize(text, volume).x;
    widgets::drawText(draw, text, ImVec2(right - volumeWidth, textY), muted || !audio ? widgets::COLOR_BAD : widgets::COLOR_TEXT, volume);
    right -= volumeWidth + layout.px(24.0f);

    if (showSMeter) {
        float snr = gui::waterfall.selectedVFOSNR;
        float barWidth = layout.px(120.0f);
        float barHeight = layout.px(12.0f);
        ImVec2 barMin(right - barWidth, min.y + (height - barHeight) * 0.5f);
        ImVec2 barMax(right, barMin.y + barHeight);
        float fill = std::clamp(snr / 40.0f, 0.0f, 1.0f);
        draw->AddRectFilled(barMin, barMax, widgets::COLOR_ROW, layout.px(4.0f));
        if (fill > 0.0f) {
            draw->AddRectFilled(barMin, ImVec2(barMin.x + barWidth * fill, barMax.y),
                snr >= scannerThreshold ? widgets::COLOR_GOOD : widgets::COLOR_ACCENT, layout.px(4.0f));
        }
        right -= barWidth + layout.px(10.0f);
        std::string snrText = formatText("SNR %.0f dB", snr);
        float snrWidth = widgets::textSize(text, snrText).x;
        widgets::drawText(draw, text, ImVec2(right - snrWidth, textY), widgets::COLOR_TEXT, snrText);
        right -= snrWidth + layout.px(24.0f);
    }

    float x = min.x + layout.px(12.0f);
    x += widgets::drawChip(draw, layout, ImVec2(x, chipY), chipHeight, radio.available() ? radio.modeName() : "---",
        widgets::COLOR_ACCENT, IM_COL32(6, 22, 30, 255)) + layout.px(12.0f);
    bool playing = gui::mainWindow.isPlaying();
    std::string state = playing ? "RX" : "STOPPED";
    widgets::drawText(draw, text, ImVec2(x, textY), playing ? widgets::COLOR_GOOD : widgets::COLOR_TEXT_DIM, state);
    x += widgets::textSize(text, state).x + layout.px(16.0f);
    if (scannerRunning) {
        x += widgets::drawChip(draw, layout, ImVec2(x, chipY), chipHeight, scannerHolding ? "HOLD" : "SCAN",
            widgets::COLOR_WARN, IM_COL32(40, 26, 0, 255)) + layout.px(16.0f);
    }
    std::string source = sigpath::sourceManager.getSelectedSourceName();
    if (x < right) {
        widgets::drawText(draw, text, ImVec2(x, textY), widgets::COLOR_TEXT_DIM, source.empty() ? "NO SOURCE" : source, right);
    }
}

void HandheldUI::drawInfoRow(const widgets::Layout& layout, ImVec2 min, ImVec2 max) {
    std::vector<std::string> chips = {
        "BW " + widgets::formatBandwidth(radio.bandwidth()),
        "STEP " + widgets::formatBandwidth(tuningStep),
        bandName(),
    };
    if (radio.available() && radio.mode() == RADIO_IFACE_MODE_WFM) { chips.push_back(radio.stereo() ? "STEREO" : "MONO"); }
    if (!basicMode) {
        if (sourceControls.available()) {
            chips.push_back(sourceControls.agc() ? "AGC AUTO" : "GAIN " + gainText(sourceControls));
        }
        chips.push_back(radio.squelchEnabled() ? formatText("SQ %.0f dB", radio.squelchLevel()) : "SQ OFF");
    }

    // Keep only the chips that fit, then centre them under the frequency.
    float padding = layout.px(12.0f);
    float spacing = layout.px(10.0f);
    float available = max.x - min.x;
    std::vector<float> widths;
    float total = 0.0f;
    for (const std::string& chip : chips) {
        float width = widgets::textSize(layout.small, chip).x + padding * 2.0f;
        float next = total + (widths.empty() ? 0.0f : spacing) + width;
        if (next > available) { break; }
        widths.push_back(width);
        total = next;
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    float height = (max.y - min.y) - layout.px(6.0f);
    float x = min.x + (available - total) * 0.5f;
    float y = min.y + layout.px(3.0f);
    for (size_t i = 0; i < widths.size(); ++i) {
        widgets::drawChip(draw, layout, ImVec2(x, y), height, chips[i], widgets::COLOR_ROW, widgets::COLOR_TEXT);
        x += widths[i] + spacing;
    }
}

void HandheldUI::drawSpectrum(const widgets::Layout& layout, ImVec2 min, ImVec2 max) {
    float height = max.y - min.y;
    if (!waterfallVisibilityApplied || appliedWaterfallVisible != showWaterfall) {
        if (showWaterfall) { gui::waterfall.showWaterfall(); }
        else { gui::waterfall.hideWaterfall(); }
        waterfallVisibilityApplied = true;
        appliedWaterfallVisible = showWaterfall;
    }
    int desiredFFTHeight = showSpectrum ? (int)(height * (showWaterfall ? 0.5f : 1.0f)) : (int)(50.0f * style::uiScale);
    if (desiredFFTHeight != appliedFFTHeight) {
        gui::waterfall.setFFTHeight(desiredFFTHeight);
        appliedFFTHeight = desiredFFTHeight;
    }

    ImGui::SetCursorScreenPos(min);
    ImGui::BeginChild("HandheldSpectrum", ImVec2(max.x - min.x, height), false,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    // Frequency and level labels of the waterfall use the minimum text size.
    ImGui::PushFont(layout.spectrum.font);
    widgets::useTextStyle(layout.spectrum);
    gui::waterfall.draw();
    ImGui::PopFont();
    ImGui::EndChild();
}

void HandheldUI::drawPanel(const widgets::Layout& layout, const Panel& panel) {
    float width = layout.panelWidth();
    float top = layout.topBarHeight() + layout.px(6.0f);
    float bottom = layout.display.y - (showHints ? layout.hintsHeight() : 0.0f) - layout.px(6.0f);
    ImGui::SetNextWindowPos(ImVec2(layout.display.x - width - layout.px(10.0f), top));
    ImGui::SetNextWindowSize(ImVec2(width, bottom - top));

    ImVec4 border = ImGui::ColorConvertU32ToFloat4(widgets::COLOR_ACCENT);
    border.w = 0.55f;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(layout.px(12.0f), layout.px(10.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, layout.px(10.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, std::max(1.0f, layout.px(1.5f)));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, layout.px(8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::ColorConvertU32ToFloat4(widgets::COLOR_PANEL));
    ImGui::PushStyleColor(ImGuiCol_Border, border);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushFont(layout.body.font);
    ImGui::Begin("##HandheldPanel", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollWithMouse);
    widgets::useTextStyle(layout.body);

    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float contentWidth = ImGui::GetContentRegionAvail().x;
    widgets::drawText(draw, layout.title, pos, widgets::COLOR_ACCENT, panel.title);
    float lineY = pos.y + layout.title.size + layout.px(8.0f);
    draw->AddLine(ImVec2(pos.x, lineY), ImVec2(pos.x + contentWidth, lineY), IM_COL32(72, 217, 255, 90), std::max(1.0f, layout.px(1.5f)));
    ImGui::SetCursorScreenPos(ImVec2(pos.x, lineY + layout.px(10.0f)));

    if (panel.items.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(widgets::COLOR_TEXT_DIM));
        ImGui::TextWrapped("%s", panel.emptyText.c_str());
        ImGui::PopStyleColor();
    }
    else {
        ImGui::BeginChild("##HandheldPanelRows", ImVec2(0.0f, 0.0f), false);
        int& selected = selection();
        selected = std::clamp(selected, 0, (int)panel.items.size() - 1);
        bool selectedOutOfView = false;
        // In focus mode the hidden cursor must not highlight a second row.
        bool allowHover = input.inputMode() != handheld::InputMode::GamepadNavigation;
        bool acted = false;
        for (int i = 0; i < (int)panel.items.size(); ++i) {
            const MenuItem& item = panel.items[i];
            bool outOfView = false;
            ImGui::PushID(i);
            widgets::RowAction action = widgets::menuRow(layout, item.label, item.value, i == selected,
                (bool)item.adjust, item.submenu, scrollToSelection, &outOfView, allowHover);
            ImGui::PopID();
            if (i == selected && outOfView) { selectedOutOfView = true; }
            if (action == widgets::RowAction::None || acted) { continue; }

            // Mouse clicks select the row and act on it.
            acted = true;
            selected = i;
            if (action == widgets::RowAction::Decrease && item.adjust) { item.adjust(-1); }
            else if (action == widgets::RowAction::Increase && item.adjust) { item.adjust(1); }
            else if (item.activate) { item.activate(); }
            else if (item.adjust) { item.adjust(1); }
        }
        ImGui::EndChild();
        // Keep scrolling until the focused row is fully visible.
        scrollToSelection = selectedOutOfView;
    }

    ImGui::End();
    ImGui::PopFont();
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(5);
}

void HandheldUI::drawToast(const widgets::Layout& layout) {
    if (toast.empty() || ImGui::GetTime() >= toastUntil) { return; }
    const widgets::TextStyle& text = layout.body;
    ImVec2 size = widgets::textSize(text, toast);
    float paddingX = layout.px(24.0f);
    float paddingY = layout.px(12.0f);
    float bottom = layout.display.y - ((enabled && showHints) ? layout.hintsHeight() : 0.0f) - layout.px(24.0f);
    ImVec2 min((layout.display.x - size.x) * 0.5f - paddingX, bottom - size.y - paddingY * 2.0f);
    ImVec2 max(min.x + size.x + paddingX * 2.0f, bottom);
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    draw->AddRectFilled(min, max, IM_COL32(15, 20, 25, 238), layout.px(10.0f));
    draw->AddRect(min, max, widgets::COLOR_ACCENT, layout.px(10.0f), 0, std::max(1.0f, layout.px(2.0f)));
    widgets::drawText(draw, text, ImVec2(min.x + paddingX, min.y + paddingY), widgets::COLOR_TEXT, toast);
}
