#include "handheld_ui.h"
#include "bands.h"
#include "gamepad_mappings.h"

#include <backend.h>
#include <core.h>
#include <gui/gui.h>
#include <gui/style.h>
#include <gui/tuner.h>
#include <signal_path/signal_path.h>
#include <interfaces/radio.h>
#include <utils/flog.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <numeric>
#include <sstream>

#ifndef __ANDROID__
#include <GLFW/glfw3.h>
#endif

using handheld::Action;
using ScanTask = handheld::ScanEngine::Task;
namespace widgets = handheld::widgets;

namespace {

constexpr double TUNING_STEPS[] = {
    1.0, 10.0, 50.0, 100.0, 500.0, 1000.0, 2500.0, 5000.0,
    6250.0, 8333.0, 10000.0, 12500.0, 25000.0, 50000.0, 100000.0,
    250000.0, 500000.0, 1000000.0
};

constexpr int TUNING_STEP_COUNT = sizeof(TUNING_STEPS) / sizeof(TUNING_STEPS[0]);

const char* MODE_NAMES[] = { "NFM", "WFM", "AM", "DSB", "USB", "CW", "LSB", "RAW" };

// Scan widths for a custom range when the receiver is still on another mode.
constexpr float SCAN_BANDWIDTHS[] = { 12500, 150000, 10000, 4600, 2800, 200, 2800, 48000 };
// A scan with no usable spectrum for this long gives up.
static constexpr double SCAN_NO_DATA_SECONDS = 3.0;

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

std::string sampleRateText(double rate) {
    return rate >= 1000000.0 ? formatText("%.3f MS/s", rate / 1000000.0) : formatText("%.0f kS/s", rate / 1000.0);
}

}

// ---------------------------------------------------------------------------
// Lifecycle and settings

void HandheldUI::init() {
    handheldOnly = core::args["handheld-only"].b();
    loadSettings();
    setupGamepad();
    flog::info("Handheld input: analog sticks {0}", hasSticks ? "yes" : "no");
    input.setHandheldOnly(handheldOnly);
    loadControls();
    loadScript();
    if (handheldOnly) {
        // There is no desktop frontend to fall back to, whatever the config
        // or command line say.
        enabled = true;
        virtualMouseConfig.enabled = false;
    }
    else {
        if (core::args["handheld"].b()) { enabled = true; }
        if (core::args["desktop"].b()) { enabled = false; }
    }
    // Focus is managed by ControllerInput. ImGui's own gamepad navigation
    // would claim L1/R1/L2/R2, which are volume and mouse buttons here.
    ImGui::GetIO().ConfigFlags &= ~(ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard);
    radio.setInterfaceName(gui::mainWindow.getSelectedVFO());
    sourceControls.refresh();
    if (radio.available()) { radio.setTuningStep(snapInterval(tuningStep, activeBand())); }
    recording.init((std::string)core::args["root"], &radio, &sourceControls);
    // The radio and source modules restore their own saved state. Applying
    // the band here would discard manual gain and filter changes.

    // Development aid: open a screen directly, e.g. for layout screenshots.
    if (const char* start = std::getenv("SDRPP_HANDHELD_SCREEN")) {
        static const std::pair<const char*, Screen> names[] = {
            { "quick", Screen::Quick }, { "menu", Screen::Menu }, { "bands", Screen::Bands },
            { "radio", Screen::Radio }, { "memories", Screen::Memories }, { "presets", Screen::Memories }, { "scanner", Screen::Scanner }, { "source", Screen::Source },
            { "audio", Screen::Audio }, { "display", Screen::Display }, { "settings", Screen::Settings },
            { "exit", Screen::ExitConfirm }, { "biast", Screen::BiasTConfirm },
            { "devices", Screen::Devices }, { "audiodevices", Screen::AudioDevices },
            { "recording", Screen::Recording }, { "station", Screen::Station }, { "controls", Screen::Controls },
            { "mapping", Screen::ButtonMapping }, { "shortcuts", Screen::Shortcuts }, { "test", Screen::ControllerTest }
        };
        for (const auto& [name, target] : names) {
            if (std::strcmp(start, name) == 0) { openScreen(target); }
        }
        if (std::strcmp(start, "spectrum") == 0 && handheldOnly) { spectrumOnly = true; }
        if (std::strcmp(start, "mouse") == 0 && handheldOnly) { keepMouseMode = true; }
    }
    if (const char* fake = std::getenv("SDRPP_HANDHELD_FAKE_RDS")) {
        std::string text = fake;
        size_t bar = text.find('|');
        fakeRdsName = text.substr(0, bar);
        fakeRdsText = bar == std::string::npos ? "" : text.substr(bar + 1);
    }
    flog::info("Handheld UI: {0}{1}", enabled ? "ON" : "OFF", handheldOnly ? " (handheld only)" : "");
}

void HandheldUI::setupGamepad() {
#ifndef __ANDROID__
    // GLFW only treats a joystick as a gamepad when it has a mapping for it,
    // and it does not read SDL's. PortMaster writes the device's mapping to
    // the file in SDL_GAMECONTROLLERCONFIG_FILE; the launcher copies it next
    // to config.json.
    std::string mappings;
    auto append = [&](const std::string& path) {
        std::ifstream file(path);
        if (!file) { return; }
        std::stringstream text;
        text << file.rdbuf();
        mappings += text.str() + "\n";
        flog::info("Handheld input: gamepad mappings from {0}", path);
    };
    append((std::string)core::args["root"] + "/gamecontrollerdb.txt");
    if (const char* path = std::getenv("SDL_GAMECONTROLLERCONFIG_FILE")) { append(path); }
    if (const char* text = std::getenv("SDL_GAMECONTROLLERCONFIG")) { mappings += std::string(text) + "\n"; }
    std::string normalized = handheld::normalizeMappingGuids(mappings);
    if (!normalized.empty()) { glfwUpdateGamepadMappings(normalized.c_str()); }

    int present = 0;
    bool fallbackJoystickSet = false;
    bool glfwGamepad = false;
    for (int joystick = GLFW_JOYSTICK_1; joystick <= GLFW_JOYSTICK_LAST; ++joystick) {
        if (!glfwJoystickPresent(joystick)) { continue; }
        ++present;
        const char* name = glfwGetJoystickName(joystick);
        const char* guid = glfwGetJoystickGUID(joystick);
        std::string how = "GLFW";
        if (!glfwJoystickIsGamepad(joystick) && name && guid) {
            // Same pad, different GUID (another SDL or kernel version).
            std::string mapping = handheld::mappingForName(mappings, name, guid);
            if (!mapping.empty()) { glfwUpdateGamepadMappings(mapping.c_str()); }
            how = "GLFW, by name";
        }
        if (!glfwJoystickIsGamepad(joystick) && name && guid && !fallbackJoystickSet) {
            // GLFW 3.3 silently drops mappings with SDL output modifiers
            // ("+leftx:b5"); apply the mapping in SDR++ instead.
            std::string line = handheld::findMapping(mappings, name, guid);
            handheld::GamepadMapping mapping;
            if (!line.empty() && handheld::parseMapping(line, mapping)) {
                input.setFallbackMapping(joystick, mapping);
                fallbackJoystickSet = true;
                how = "SDR++";
            }
            flog::info("Handheld input: SDL mapping for \"{0}\": {1}", name, line.empty() ? "none" : line);
        }
        int axes = 0;
        int buttons = 0;
        int hats = 0;
        glfwGetJoystickAxes(joystick, &axes);
        glfwGetJoystickButtons(joystick, &buttons);
        glfwGetJoystickHats(joystick, &hats);
        bool gamepad = glfwJoystickIsGamepad(joystick) || how == "SDR++";
        if (gamepad && !glfwGamepad && name && guid) {
            // Sticks count only when the mapping maps them; without a
            // readable line (GLFW's built-in mappings), the raw axes decide.
            handheld::GamepadMapping sticks;
            std::string line = handheld::findMapping(mappings, name, guid);
            hasSticks = !line.empty() && handheld::parseMapping(line, sticks) ? sticks.hasSticks() : axes >= 4;
        }
        glfwGamepad = glfwGamepad || gamepad;
        flog::info("Handheld input: joystick {0} \"{1}\" GUID {2}, {3} axes, {4} buttons, {5} hats, gamepad: {6}",
            joystick, name ? name : "?", guid ? guid : "?", axes, buttons, hats, gamepad ? "yes (" + how + ")" : "NO MAPPING");
    }
    if (!present) { flog::warn("Handheld input: GLFW sees no joystick"); }
    if (glfwGamepad) { return; }

    // GLFW lists no usable pad (the R35S under Westonpack): log every input
    // device and read the first one with an SDL mapping directly.
    bool opened = false;
    for (const handheld::EvdevGamepad::DeviceInfo& device : handheld::EvdevGamepad::scan()) {
        std::string state = device.openError ? "open error " + std::to_string(device.openError) : "open ok";
        if (device.libcError != device.openError) {
            state += device.libcError ? ", libc open error " + std::to_string(device.libcError) : ", libc open ok";
        }
        if (device.grabbed) { state += ", grabbed by another process"; }
        flog::info("Handheld input: evdev {0} \"{1}\" GUID {2}, {3} buttons, {4} axes, {5} hats, {6}",
            device.path, device.name, device.guid, device.buttons, device.axes, device.hats, state);
        if (opened || device.openError || device.buttons < 4) { continue; }
        std::string line = handheld::findMapping(mappings, device.name, device.guid);
        handheld::GamepadMapping mapping;
        if (line.empty() || !handheld::parseMapping(line, mapping)) { continue; }
        if (input.setEvdevGamepad(device.path, mapping)) {
            opened = true;
            hasSticks = device.axes > 0 && mapping.hasSticks();
            flog::info("Handheld input: reading {0} directly, gamepad: yes (evdev), SDL mapping: {1}", device.path, line);
        }
    }
    if (!opened) { flog::warn("Handheld input: no gamepad with an SDL mapping in /dev/input either"); }
#endif
}

void HandheldUI::processInput() {
    float deltaTime = std::min(ImGui::GetIO().DeltaTime, 0.1f);
    runScript();
    input.setTesting(screen == Screen::ControllerTest);
    input.update(deltaTime, deadzone, virtualMouseConfig, enabled);
    if (input.resetRequested()) {
        resetControls();
        showToast("CONTROLS RESTORED TO DEFAULTS");
    }
    updateCapture();
    runShortcuts();

    int gamepadState = input.connected() ? 1 : 0;
    if (gamepadState != loggedGamepadState) {
        loggedGamepadState = gamepadState;
        flog::info("Handheld input: native gamepad {0}", gamepadState ? "detected" : "not detected");
    }
    if (enabled && !gamepadHintShown && !input.connected() && ImGui::GetTime() > 3.0) {
        gamepadHintShown = true;
        showToast("NO NATIVE GAMEPAD - SEE README (FALLBACK CONTROLS)");
    }

    std::string sourceError = gui::mainWindow.takeSourceError();
    if (!sourceError.empty()) { showToast(sourceError); }

    if (screen != Screen::ControllerTest) { handleAudioButtons(); }
    applyPendingSampleRate();
    logDisplayAndLoad();
    updateRds();
    updateAutoLevel();
    if (keepMouseMode) { input.setMouseMode(true); }
    if (input.mouseModeActive() != lastMouseMode) {
        lastMouseMode = input.mouseModeActive();
        showToast(lastMouseMode ? "MOUSE ON - " + buttonLabel(handheld::Function::Confirm) + " CLICKS, " +
            buttonLabel(handheld::Function::Mouse) + " TURNS IT OFF" : std::string("MOUSE OFF"));
    }

    // First start of a new install: the radio module still has its generic
    // defaults (European 50 us de-emphasis), so apply the saved band once.
    if (!bandInitialized && radio.available()) {
        bandInitialized = true;
        saveSetting("handheldBandInitialized", true);
        if (bandIndex >= 0) { applyBand(bandIndex, false); }
    }
    migrateSettings();
    // The sink saves its mute state; undo a scanner mute left by a kill.
    if (scanMuted && !scanActive()) { setScanMute(false); }
    updateScanner();
    updateScanAdjustment();
    updateRecording();

    if (screen == Screen::ControllerTest) {
        // Every button is being tested here: holding Back or Menu leaves.
        if (input.longPressed(Action::Back) || input.longPressed(Action::Menu)) { goBack(); }
    }
    else if (input.longPressed(Action::Menu)) {
        if (handheldOnly) {
            spectrumOnly = !spectrumOnly;
            openScreen(Screen::Main, false);
            showToast(spectrumOnly ? "SPECTRUM VIEW - HOLD " + buttonLabel(handheld::Function::Menu) + " TO RETURN" : std::string("RECEIVER VIEW"));
        }
        else {
            setEnabled(!enabled);
            showToast(enabled ? std::string("HANDHELD UI") : "DESKTOP UI - HOLD " + buttonLabel(handheld::Function::Menu) + " TO RETURN");
        }
    }
}

void HandheldUI::logDisplayAndLoad() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.DisplaySize.x > 0.0f && (io.DisplaySize.x != loggedDisplay.x || io.DisplaySize.y != loggedDisplay.y)) {
        loggedDisplay = io.DisplaySize;
        widgets::Layout layout = widgets::makeLayout(fontScale);
        flog::info("Handheld display: {0}x{1}, framebuffer scale {2}, {3} layout, scale {4}",
            (int)io.DisplaySize.x, (int)io.DisplaySize.y, formatText("%.2f", io.DisplayFramebufferScale.x),
            layout.compact ? "compact" : "wide", formatText("%.2f", layout.scale));
    }

    // std::clock() is the CPU time of every thread: 100% is one full core.
    double now = ImGui::GetTime();
    double cpu = (double)std::clock() / CLOCKS_PER_SEC;
    if (loadWindowStart < 0.0) {
        loadWindowStart = now;
        loadWindowCpu = cpu;
        loadWindowFrames = 0;
        return;
    }
    ++loadWindowFrames;
    double elapsed = now - loadWindowStart;
    if (elapsed < 60.0) { return; }
    flog::info("Handheld load: {0} fps, CPU {1}% of one core, {2}, {3}",
        (int)std::lround(loadWindowFrames / elapsed), (int)std::lround(100.0 * (cpu - loadWindowCpu) / elapsed),
        sourceControls.available() ? sampleRateText(sourceControls.sampleRate()) : std::string("no RTL-SDR"),
        gui::mainWindow.isPlaying() ? "receiving" : "stopped");
    loadWindowStart = now;
    loadWindowCpu = cpu;
    loadWindowFrames = 0;
}

void HandheldUI::drawOverlay() {
    drawToast(widgets::makeLayout(fontScale));
    input.drawVirtualMouse(virtualMouseConfig);
}

void HandheldUI::loadSettings() {
    core::configManager.acquire();
    enabled = core::configManager.conf["handheldUI"];
    configVersion = core::configManager.conf["handheldConfigVersion"];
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
    autoLevel = core::configManager.conf["handheldAutoLevel"];
    showHints = core::configManager.conf["handheldShowHints"];
    tuningStep = core::configManager.conf["handheldStep"];
    std::string band = core::configManager.conf["handheldBand"];
    hfDirectSampling = core::configManager.conf["handheldHfDirectSampling"];
    fmStereo = core::configManager.conf["handheldFmStereo"];
    fmRds = core::configManager.conf["handheldRds"];
    scannerStart = core::configManager.conf["handheldScannerStart"];
    scannerEnd = core::configManager.conf["handheldScannerEnd"];
    scannerStep = core::configManager.conf["handheldScannerStep"];
    // The key predates the FFT scanner, where it was the dwell per channel.
    scannerSettleMs = core::configManager.conf["handheldScannerDwellMs"];
    scannerLingerMs = core::configManager.conf["handheldScannerLingerMs"];
    scannerThreshold = core::configManager.conf["handheldScannerThreshold"];
    scannerMode = core::configManager.conf["handheldScannerMode"];
    bandInitialized = core::configManager.conf["handheldBandInitialized"];
    scanMuted = core::configManager.conf["handheldScanMuted"];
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
    scannerStep = std::max(1.0, scannerStep);
    scannerSettleMs = std::clamp(scannerSettleMs, 100, 2000);
    scannerLingerMs = std::clamp(scannerLingerMs, 0, 30000);
    scannerThreshold = std::clamp(scannerThreshold, 3.0f, 40.0f);
}

template <typename T>
void HandheldUI::saveSetting(const char* name, T value) {
    core::configManager.acquire();
    core::configManager.conf[name] = value;
    core::configManager.release(true);
}

void HandheldUI::setEnabled(bool value, bool persist) {
    if (handheldOnly && !value) { return; }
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
        if (screen == Screen::ScanAdjust) { restoreScanAdjustment(); }
        stopScanner();
        rememberBandFrequency();
        gui::waterfall.setFFTHeight(desktopFFTHeight);
        if (desktopWaterfallVisible) { gui::waterfall.showWaterfall(); }
        else { gui::waterfall.hideWaterfall(); }
        gui::mainWindow.lockWaterfallControls = false;
        gui::waterfall.bandplanStripHeight = 0.0f;
        gui::waterfall.waterfallVFOMarks = false;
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
    // The listener decides from now on, also while the scanner moves.
    if (scanMuted) {
        scanMuted = false;
        saveSetting("handheldScanMuted", false);
    }
    scanMuteDeclined = scanActive();
    showToast(muted ? "MUTED" : "AUDIO ON");
}

void HandheldUI::handleAudioButtons() {
    if (!handheldOnly) {
        changeVolume((input.repeated(Action::VolumeUp) ? 1 : 0) - (input.repeated(Action::VolumeDown) ? 1 : 0));
    }
    // Volume belongs to the system's buttons. Select mutes when released,
    // unless it was held for a zoom (Select + up/down).
    if (input.pressed(Action::Mute)) { muteChordUsed = false; }
    if (input.tapped(Action::Mute) && !muteChordUsed) { toggleMute(); }
}

void HandheldUI::migrateSettings() {
    // Needs the radio and its audio stream, like the first band.
    constexpr int CURRENT = 8;
    if (!handheldOnly || configVersion >= CURRENT || !radio.available()) { return; }
    std::string stream = audioStreamName();
    if (!sigpath::sinkManager.streamExists(stream)) { return; }
    if (configVersion < 8) {
        // 0.8: volume is the system's; the radio plays at full level. RDS is
        // on for FM unless turned off in the Radio menu.
        sigpath::sinkManager.setStreamVolume(stream, 1.0f);
        if (radio.mode() == RADIO_IFACE_MODE_WFM) { radio.setRds(fmRds); }
        flog::info("Handheld settings migrated to version {0}: volume 100%, RDS {1}", CURRENT, fmRds ? "on" : "off");
    }
    configVersion = CURRENT;
    saveSetting("handheldConfigVersion", configVersion);
}

void HandheldUI::showToast(const std::string& message) {
    toast = message;
    toastUntil = ImGui::GetTime() + 1.5;
}

void HandheldUI::updateBattery() {
    constexpr int LOW = 15;
    double now = ImGui::GetTime();
    if (now < batteryReadAt) { return; }
    batteryReadAt = now + 10.0;
    // The override lets the low battery path be tested without draining one.
    const char* root = std::getenv("SDRPP_BATTERY_DIR");
    battery = handheld::readBattery(root ? root : "/sys/class/power_supply");
    // Warn once, and again only after charging well above the limit, so a weak
    // charger that keeps dropping out does not repeat it.
    if (!battery.present || battery.percent > LOW + 5) { batteryLowWarned = false; }
    else if (battery.discharging && battery.percent <= LOW && !batteryLowWarned) {
        batteryLowWarned = true;
        // Kept apart from the toast so volume or tuning messages cannot replace it.
        batteryWarning = formatText("LOW BATTERY %d%%", battery.percent);
        batteryWarningUntil = now + 6.0;
    }
}

void HandheldUI::requestAutoLevel() {
    autoLevelStart = ImGui::GetTime();
    autoLevelSamples.clear();
}

void HandheldUI::updateAutoLevel() {
    // Never adjust while the desktop UI is in use.
    if (!enabled) {
        autoLevelBand = -2;
        autoLevelStart = -1.0;
        return;
    }
    // Tuning by hand can enter another band without selecting it.
    int band = activeBand();
    if (band < 0) {
        const auto& list = handheld::bands();
        double frequency = gui::mainWindow.getTunedFrequency();
        for (int i = 0; i < (int)list.size() && band < 0; ++i) {
            if (list[i].contains(frequency)) { band = i; }
        }
    }
    if (autoLevel && band != autoLevelBand) {
        autoLevelBand = band;
        requestAutoLevel();
    }
    if (autoLevelStart < 0.0) { return; }
    // Wait for data from the new tuning; a sweep jumps around, so start over.
    if (!gui::mainWindow.isPlaying() || scanActive()) {
        requestAutoLevel();
        return;
    }
    double elapsed = ImGui::GetTime() - autoLevelStart;
    if (elapsed < 0.5) { return; }

    int width = 0;
    float* line = gui::waterfall.acquireLatestFFT(width);
    if (line) {
        for (int i = 0; i < width; ++i) {
            if (std::isfinite(line[i]) && line[i] > -200.0f) { autoLevelSamples.push_back(line[i]); }
        }
        gui::waterfall.releaseLatestFFT();
    }
    if (elapsed < 1.5 || autoLevelSamples.size() < 100) { return; }

    // Percentiles, so that neither stations nor a single spike set the scale.
    auto percentile = [this](float fraction) {
        auto at = autoLevelSamples.begin() + (size_t)(fraction * (autoLevelSamples.size() - 1));
        std::nth_element(autoLevelSamples.begin(), at, autoLevelSamples.end());
        return *at;
    };
    float floor = std::round(percentile(0.10f) - 5.0f);
    float top = std::max(std::round(percentile(0.99f) + 10.0f), floor + 40.0f);
    // 0 dB is the highest level accepted: keep the 40 dB below it.
    top = std::min(top, 0.0f);
    floor = std::min(floor, top - 40.0f);
    gui::mainWindow.setFFTRange(floor, top);
    flog::info("Handheld auto level: {0} to {1} dB", (int)gui::mainWindow.getFFTMin(), (int)gui::mainWindow.getFFTMax());
    autoLevelStart = -1.0;
    autoLevelSamples.clear();
}

void HandheldUI::tuneSteps(int count) {
    if (!count) { return; }
    // Manual tuning takes over from the scanner.
    stopScanner();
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

void HandheldUI::changeSampleRate(int direction) {
    if (!direction || !sourceControls.available()) { return; }
    double from = pendingSampleRate > 0.0 ? pendingSampleRate : sourceControls.sampleRate();
    pendingSampleRate = sourceControls.nextSampleRate(from, direction);
    pendingSampleRateAt = ImGui::GetTime() + 0.8;
    showToast("SAMPLE RATE " + sampleRateText(pendingSampleRate));
}

void HandheldUI::applyPendingSampleRate() {
    if (pendingSampleRate <= 0.0 || ImGui::GetTime() < pendingSampleRateAt) { return; }
    double rate = pendingSampleRate;
    pendingSampleRate = 0.0;
    if (!sourceControls.available() || rate == sourceControls.sampleRate()) { return; }
    bool playing = gui::mainWindow.isPlaying();
    if (playing) {
        stopScanner(false);
        gui::mainWindow.setPlayState(false);
    }
    sourceControls.setSampleRate(rate);
    if (playing) { gui::mainWindow.setPlayState(true); }
    showToast("SAMPLE RATE " + sampleRateText(sourceControls.sampleRate()));
}

void HandheldUI::changePpm(int direction) {
    if (!direction || !sourceControls.available()) { return; }
    sourceControls.setPpm(std::clamp(sourceControls.ppm() + direction, -200, 200));
    showToast(formatText("PPM %+d", sourceControls.ppm()));
}

void HandheldUI::requestBiasT(bool value) {
    if (!sourceControls.available()) { return; }
    if (value && !sourceControls.biasT()) {
        openScreen(Screen::BiasTConfirm);
        return;
    }
    sourceControls.setBiasT(value);
    showToast(value ? "BIAS-T ON" : "BIAS-T OFF");
}

void HandheldUI::fineTune(int count) {
    if (!count) { return; }
    stopScanner();
    double step = std::max(1.0, std::round(tuningStep / 10.0));
    gui::mainWindow.tuneTo(std::max(0.0, gui::mainWindow.getTunedFrequency() + count * step));
}

void HandheldUI::zoomSpectrum(float amount) {
    // Same mapping as the desktop zoom slider: level 1 shows the whole
    // sample rate, level 0 shows 1 kHz; the span follows level squared.
    double full = gui::waterfall.getBandwidth();
    if (!amount || full <= 1000.0) { return; }
    double fraction = std::clamp((gui::waterfall.getViewBandwidth() - 1000.0) / (full - 1000.0), 0.0, 1.0);
    double level = std::clamp(std::sqrt(fraction) + amount, 0.05, 1.0);
    double span = std::min(1000.0 + level * level * (full - 1000.0), full);
    gui::waterfall.setViewBandwidth(span);
    gui::mainWindow.setViewBandwidthSlider((float)level);
    auto vfo = gui::waterfall.vfos.find(gui::waterfall.selectedVFO);
    if (vfo != gui::waterfall.vfos.end() && vfo->second) { gui::waterfall.setViewOffset(vfo->second->centerOffset); }
    showToast("SPAN " + widgets::formatBandwidth(gui::waterfall.getViewBandwidth()));
}

void HandheldUI::stepMemory(int direction) {
    refreshBookmarks();
    std::vector<int> rows;
    for (int i = 0; i < (int)bookmarks.size(); ++i) {
        if (memoriesList.empty() || bookmarks[i].listName == memoriesList) { rows.push_back(i); }
    }
    if (!bookmarksAvailable || rows.empty()) {
        showToast("NO MEMORIES - PRESS " + buttonLabel(handheld::Function::Memories) + " TO SAVE ONE");
        return;
    }
    std::stable_sort(rows.begin(), rows.end(), [this](int a, int b) { return bookmarks[a].frequency < bookmarks[b].frequency; });
    double frequency = gui::mainWindow.getTunedFrequency();
    int target = direction > 0 ? rows.front() : rows.back();
    if (direction > 0) {
        for (int row : rows) {
            if (bookmarks[row].frequency > frequency + 1.0) { target = row; break; }
        }
    }
    else {
        for (auto row = rows.rbegin(); row != rows.rend(); ++row) {
            if (bookmarks[*row].frequency < frequency - 1.0) { target = *row; break; }
        }
    }
    tuneMemory(target);
}

void HandheldUI::chooseDevice(int index) {
    if (index == sourceControls.device()) { return; }
    bool playing = gui::mainWindow.isPlaying();
    if (playing) {
        stopScanner(false);
        gui::mainWindow.setPlayState(false);
    }
    sourceControls.setDevice(index);
    if (playing) { gui::mainWindow.setPlayState(true); }
    int current = sourceControls.device();
    showToast("DEVICE " + (current >= 0 && current < (int)deviceNames.size() ? deviceNames[current] : std::string("NONE")));
}

RadioRdsInfo HandheldUI::rdsInfo() const {
    if (!fakeRdsName.empty() || !fakeRdsText.empty()) {
        RadioRdsInfo fake;
        fake.name = fakeRdsName;
        fake.text = fakeRdsText;
        return fake;
    }
    return radio.rdsInfo();
}

bool HandheldUI::rdsShown() const {
    if (!fakeRdsName.empty() || !fakeRdsText.empty()) { return true; }
    return radio.available() && radio.mode() == RADIO_IFACE_MODE_WFM && radio.rds();
}

void HandheldUI::setRds(bool value) {
    radio.setRds(value);
    fmRds = value;
    saveSetting("handheldRds", fmRds);
    showToast(value ? "RDS ON" : "RDS OFF");
}

void HandheldUI::updateRds() {
    if (!radio.available()) {
        rdsOverlayApplied = -1;
        return;
    }
    // The module's box on the spectrum only makes sense in the desktop UI.
    int overlay = enabled ? 0 : 1;
    if (overlay != rdsOverlayApplied) {
        radio.setRdsOverlay(overlay == 1);
        rdsOverlayApplied = overlay;
    }
    // A new station: the previous one's name must not linger for 5 s.
    double frequency = gui::mainWindow.getTunedFrequency();
    if (std::abs(frequency - rdsFrequency) > 1000.0) {
        rdsFrequency = frequency;
        if (radio.mode() == RADIO_IFACE_MODE_WFM) { radio.resetRds(); }
    }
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

void HandheldUI::applyBand(int index, bool restoreLast) {
    const auto& list = handheld::bands();
    if (index < 0 || index >= (int)list.size()) { return; }
    stopScanner(false);
    if (restoreLast) { rememberBandFrequency(); }
    const handheld::Band& band = list[index];
    bandIndex = index;
    bandGroupChoice[band.group] = index;
    saveSetting("handheldBand", band.shortName);

    // Mode first: switching demodulator reloads its own saved settings.
    if (radio.available()) {
        radio.setMode(band.mode);
        if (band.deemphasisUs >= 0) { radio.setDeemphasis(band.deemphasisUs); }
        if (band.mode == RADIO_IFACE_MODE_WFM) {
            radio.setStereo(band.stereo && fmStereo);
            radio.setRds(fmRds);
        }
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
    if (restoreLast && saved.is_object() && saved.contains(band.shortName) && saved[band.shortName].is_number()) {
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
    // B stops the scanner; held with up/down it seeks the next station.
    if (input.pressed(Action::Back)) { stopScanner(); }
    bool seek = input.down(Action::Back);
    // Handheld only: Select + up/down zooms the spectrum in steps.
    bool zoomChord = handheldOnly && input.down(Action::Mute);
    if (seek && input.pressed(Action::Up)) { startScan(ScanTask::Seek, 1); }
    if (seek && input.pressed(Action::Down)) { startScan(ScanTask::Seek, -1); }
    if (zoomChord && !seek && (input.repeated(Action::Up) || input.repeated(Action::Down))) {
        muteChordUsed = true;
        zoomSpectrum(input.repeated(Action::Up) ? 0.1f : -0.1f);
    }
    if (!seek && !zoomChord && input.repeated(Action::Up)) { changeStep(1); }
    if (!seek && !zoomChord && input.repeated(Action::Down)) { changeStep(-1); }
    if (input.repeated(Action::StepDown)) { changeStep(-1); }
    if (input.repeated(Action::StepUp)) { changeStep(1); }
    if (input.pressed(Action::Alt)) { changeBandwidth(1, true); }
    if (input.pressed(Action::Favorite)) { openScreen(Screen::Memories); }
    if (input.pressed(Action::Confirm)) { openScreen(Screen::Quick); }
    if (input.tapped(Action::Menu)) { openScreen(Screen::Menu); }
    if (input.pressed(Action::SeekUp)) { startScan(ScanTask::Seek, 1); }
    if (input.pressed(Action::SeekDown)) { startScan(ScanTask::Seek, -1); }
    if (input.pressed(Action::MemoryPrevious)) { stepMemory(-1); }
    if (input.pressed(Action::MemoryNext)) { stepMemory(1); }

    // Handheld-only ports: the right stick fine-tunes (X) and zooms (Y, up
    // zooms in). Both are 0 while it drives the virtual mouse.
    float fine = input.fineTuneAxis();
    if (fine != 0.0f) {
        fineTuneAccumulator += fine * deltaTime * (4.0 + 16.0 * std::abs(fine)) * tuneSensitivity;
        int wholeSteps = (int)fineTuneAccumulator;
        if (wholeSteps) {
            fineTune(wholeSteps);
            fineTuneAccumulator -= wholeSteps;
        }
    }
    else { fineTuneAccumulator = 0.0; }
    float zoom = input.zoomAxis();
    if (zoom != 0.0f) { zoomSpectrum(-zoom * deltaTime * 0.8f); }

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

handheld::ScanSettings HandheldUI::scanSettings(int band, bool preset) const {
    handheld::ScanSettings settings;
    if (band >= 0) {
        const handheld::Band& info = handheld::bands()[band];
        settings.grid = { info.minHz, info.maxHz, (double)info.stepHz, (double)info.gridOffsetHz };
    }
    else {
        settings.grid = { std::min(scannerStart, scannerEnd), std::max(scannerStart, scannerEnd), scannerStep, 0.0 };
    }
    if (preset) { settings.channelWidthHz = band >= 0 ? handheld::bands()[band].bandwidthHz : SCAN_BANDWIDTHS[scannerMode]; }
    else { settings.channelWidthHz = radio.available() ? radio.bandwidth() : settings.grid.stepHz; }
    settings.thresholdDb = scannerThreshold;
    settings.settleSeconds = scannerSettleMs / 1000.0;
    settings.lingerSeconds = scannerLingerMs / 1000.0;
    return settings;
}

std::string HandheldUI::scanRangeName() const {
    if (scanPreset != handheld::ScanPreset::CurrentBand) { return handheld::scanPresetName(scanPreset); }
    int band = activeBand();
    return band >= 0 ? handheld::bands()[band].shortName : "CUSTOM";
}

void HandheldUI::startScan(ScanTask task, int direction, bool preset) {
    if (!radio.available()) {
        showToast("NO RADIO VFO");
        return;
    }
    if (!gui::mainWindow.isPlaying()) {
        showToast("START THE RECEIVER FIRST");
        return;
    }
    if (!sigpath::sourceManager.hasCaptureTuning()) {
        showToast("THIS SOURCE DOES NOT REPORT SCAN TUNING");
        return;
    }
    stopScanner(false);
    double from = gui::mainWindow.getTunedFrequency();
    double now = ImGui::GetTime();
    scanUsingPreset = preset && scanPreset != handheld::ScanPreset::CurrentBand;
    auto ranges = scanUsingPreset ? handheld::scanPresetBands(scanPreset) : std::vector<int>{};
    if (ranges.empty()) { ranges.push_back(scanUsingPreset ? -1 : activeBand()); }
    scanLegs.clear();
    scanLeg = 0;
    scanLegTask = task;
    scanDirection = direction;
    sweepOrigin = from;
    sweepDirectSampling = sourceControls.available() ? sourceControls.directSampling() : 0;
    scanBefore = { radio.mode(), radio.bandwidth(), radio.deemphasis(), radio.stereo() };
    scanBand = ranges.front();
    if (scanBand >= 0 && task != ScanTask::Sweep) {
        ranges = handheld::scanRoute(ranges, from, direction);
        scanBand = ranges.front();
        if (ranges.size() > 1) { scanLegs = ranges; }
        if (scanUsingPreset) { applyScanBand(scanBand); }
    }
    else if (scanBand < 0 && task != ScanTask::Sweep && (scanUsingPreset || task != ScanTask::Seek)) {
        radio.setMode(scannerMode);
        if (scanUsingPreset) { radio.setBandwidth(SCAN_BANDWIDTHS[scannerMode]); }
    }
    handheld::ScanSettings settings = scanSettings(scanBand, scanUsingPreset);
    settings.wrap = scanLegs.empty();
    scanMuteDeclined = false;
    scanFrameAt = now;
    if (task == ScanTask::Seek) {
        scanner.seek(settings, from, direction, now);
        showToast(direction > 0 ? "SEEK UP" : "SEEK DOWN");
    }
    else if (task == ScanTask::Scan) {
        scanner.scan(settings, from, now);
        showToast("SCAN " + scanRangeName());
    }
    else if (task == ScanTask::Sweep) {
        sweepBands = std::move(ranges);
        sweepBand = 0;
        startSweepSegment();
        showToast("SWEEP " + scanRangeName());
    }
    setScanMute(true);
}

void HandheldUI::applyScanBand(int index) {
    const auto& band = handheld::bands()[index];
    radio.setMode(band.mode);
    radio.setBandwidth(band.bandwidthHz);
    if (band.deemphasisUs >= 0) { radio.setDeemphasis(band.deemphasisUs); }
    if (band.mode == RADIO_IFACE_MODE_WFM) { radio.setStereo(band.stereo && fmStereo); }
    if (sourceControls.available()) {
        int direct = band.hf && hfDirectSampling ? 2 : 0;
        if (direct != sourceControls.directSampling()) { sourceControls.setDirectSampling(direct); }
    }
}

// The engine reached the end of one band of a preset: go on with the next. A
// Seek gives up once it is through the first band a second time, which covers
// the part behind where it started.
void HandheldUI::startNextScanBand() {
    if (++scanLeg > scanLegs.size() && scanLegTask == ScanTask::Seek) {
        restoreSeekReception();
        setScanMute(false);
        showToast("NO STATION FOUND");
        return;
    }
    scanBand = scanLegs[scanLeg % scanLegs.size()];
    applyScanBand(scanBand);
    handheld::ScanSettings settings = scanSettings(scanBand, scanUsingPreset);
    settings.wrap = false;
    // Outside every band: the engine starts at the near end of this one.
    double from = scanDirection > 0 ? 0.0 : 1e12;
    if (scanLegTask == ScanTask::Seek) { scanner.seek(settings, from, scanDirection, ImGui::GetTime()); }
    else { scanner.scan(settings, from, ImGui::GetTime()); }
}

void HandheldUI::restoreSeekReception() {
    // The mode first: it resets the bandwidth.
    if (radio.mode() != scanBefore.mode) { radio.setMode(scanBefore.mode); }
    if (radio.bandwidth() != scanBefore.bandwidth) { radio.setBandwidth(scanBefore.bandwidth); }
    if (radio.deemphasis() != scanBefore.deemphasis) { radio.setDeemphasis(scanBefore.deemphasis); }
    if (scanBefore.mode == RADIO_IFACE_MODE_WFM && radio.stereo() != scanBefore.stereo) { radio.setStereo(scanBefore.stereo); }
    if (sourceControls.available() && sourceControls.directSampling() != sweepDirectSampling) {
        sourceControls.setDirectSampling(sweepDirectSampling);
    }
    gui::mainWindow.tuneTo(sweepOrigin);
}

void HandheldUI::startSweepSegment() {
    scanBand = sweepBands[sweepBand];
    if (scanBand >= 0 && sourceControls.available()) {
        int mode = handheld::bands()[scanBand].hf && hfDirectSampling ? 2 : 0;
        if (mode != sourceControls.directSampling()) { sourceControls.setDirectSampling(mode); }
    }
    sweepCollected = 0;
    scanner.sweep(scanSettings(scanBand, scanUsingPreset), sweepOrigin, ImGui::GetTime());
}

void HandheldUI::restoreSweepReception() {
    if (sourceControls.available() && sourceControls.directSampling() != sweepDirectSampling) {
        sourceControls.setDirectSampling(sweepDirectSampling);
    }
    gui::mainWindow.tuneTo(sweepOrigin);
    sweepBands.clear();
}

void HandheldUI::stopScanner(bool announce) {
    if (!scanActive()) { return; }
    scanMonitoring = false;
    ScanTask task = scanner.task();
    scanner.stop();
    setScanMute(false);
    // An interrupted seek or sweep returns to where it started; a scan
    // stays on whatever it was listening to.
    if (task == ScanTask::Sweep) { restoreSweepReception(); }
    else if (task == ScanTask::Seek) { restoreSeekReception(); }
    if (announce) { showToast("SCAN STOPPED"); }
}

void HandheldUI::updateScanner() {
    if (!scanActive()) { return; }
    if (!gui::mainWindow.isPlaying() || !radio.available()) {
        stopScanner();
        return;
    }
    if (scanMonitoring) {
        updateScanMonitoring();
        return;
    }
    if (!sigpath::sourceManager.hasCaptureTuning()) {
        stopScanner(false);
        showToast("THIS SOURCE DOES NOT REPORT SCAN TUNING");
        return;
    }
    handheld::ScanEngine::Step step;
    const auto tuning = sigpath::sourceManager.captureTuning();
    double viewCenter = tuning.centerHz + gui::waterfall.getViewOffset();
    double half = gui::waterfall.getViewBandwidth() / 2.0;
    double start = 0.0;
    double span = 0.0;
    if (gui::waterfall.copyScanBins(tuning.id, tuning.centerHz, viewCenter - half, viewCenter + half,
            scanReceiverBins, start, span, scanReceiverSerial, SCAN_POINTS, &scanFineBins)) {
        int count = (int)scanReceiverBins.size();
        handheld::Spectrum spectrum{ scanReceiverBins.data(), count, start, span, tuning.centerHz,
            scanFineBins.data(), (int)scanFineBins.size() };
        scanFrameAt = ImGui::GetTime();
        step = scanner.update(scanFrameAt, spectrum);
    }
    else if (ImGui::GetTime() - scanFrameAt > SCAN_NO_DATA_SECONDS) {
        // A refused frequency, or a source that stopped delivering.
        stopScanner(false);
        showToast("SCAN STOPPED - NO DATA AT THIS FREQUENCY");
        return;
    }
    if (!sweepBands.empty()) { collectSweepResults(); }
    executeScanStep(step);
}

void HandheldUI::executeScanStep(const handheld::ScanEngine::Step& step) {
    using Kind = handheld::ScanEngine::Command::Kind;
    using Event = handheld::ScanEngine::Event;
    if (step.event == Event::SweepDone && !sweepBands.empty()) {
        if (++sweepBand < sweepBands.size()) { startSweepSegment(); }
        else {
            restoreSweepReception();
            setScanMute(false);
            showToast("SWEEP COMPLETE - OPEN RESULTS");
        }
        return;
    }
    if (step.event == Event::EndOfRange && !scanLegs.empty()) {
        startNextScanBand();
        return;
    }
    // Nothing found, or a stalled tuner (which ends the whole route): back to
    // what was being received. The engine only knows its own band.
    if (step.event == Event::NotFound) {
        restoreSeekReception();
        setScanMute(false);
        showToast("NO STATION FOUND");
        return;
    }
    double frequency = step.command.frequencyHz;
    if (step.command.kind == Kind::TuneCenter) {
        // The whole next window becomes visible to the FFT.
        tuner::centerTuning(gui::mainWindow.getSelectedVFO(), frequency);
    }
    else if (step.command.kind == Kind::TuneChannel) {
        gui::mainWindow.tuneTo(frequency);
    }

    if (step.event == Event::Found) { showToast("STATION " + widgets::formatFrequency(frequency)); }
    // Audio only on a station.
    setScanMute(scanner.running() && !scanner.holding());
}

void HandheldUI::setScanMute(bool mute) {
    std::string stream = audioStreamName();
    if (!sigpath::sinkManager.streamExists(stream)) { return; }
    if (mute && !scanMuted && !scanMuteDeclined && !sigpath::sinkManager.getStreamMuted(stream)) {
        sigpath::sinkManager.setStreamMuted(stream, true);
        scanMuted = true;
        saveSetting("handheldScanMuted", true);
    }
    else if (!mute && scanMuted) {
        sigpath::sinkManager.setStreamMuted(stream, false);
        scanMuted = false;
        saveSetting("handheldScanMuted", false);
    }
}

void HandheldUI::collectSweepResults() {
    const auto& found = scanner.found();
    if (sweepCollected == found.size()) { return; }
    const handheld::Band* band = scanBand >= 0 ? &handheld::bands()[scanBand] : nullptr;
    for (; sweepCollected < found.size(); ++sweepCollected) {
        const auto& station = found[sweepCollected];
        auto [it, added] = scanResults.try_emplace(std::llround(station.frequencyHz));
        ScanResult& result = it->second;
        result.snr = station.snrDb;
        if (!added) { continue; }
        result.band = scanBand;
        result.mode = band ? (scanUsingPreset ? band->mode : radio.mode()) : scannerMode;
        result.bandwidth = scanUsingPreset ? (band ? (float)band->bandwidthHz : SCAN_BANDWIDTHS[scannerMode]) : radio.bandwidth();
        result.deemphasis = band ? band->deemphasisUs : -1;
        result.stereo = result.mode == RADIO_IFACE_MODE_WFM && (!band || band->stereo) && fmStereo;
        result.hf = band ? band->hf : station.frequencyHz < 30000000.0;
    }
}

std::string HandheldUI::scanStatus() const {
    if (scanMonitoring) { return "MONITOR"; }
    switch (scanner.task()) {
        case ScanTask::Seek: return "SEEK";
        case ScanTask::Scan: return scanner.isPaused() ? "PAUSE" : (scanner.holding() ? "HOLD" : "SCAN");
        case ScanTask::Sweep: return formatText("SWEEP %d%%",
            sweepBands.empty() ? (int)(scanner.progress() * 100.0f) :
                (int)((sweepBand + scanner.progress()) * 100.0f / sweepBands.size()));
        default: return "";
    }
}

std::string HandheldUI::memoryName(const std::string& prefix, double frequency) const {
    // kHz below 30 MHz, as on shortwave receivers.
    long long hz = std::llround(frequency);
    bool whole = hz % 1000 == 0;
    if (hz < 30000000) { return formatText(whole ? "%s %.0f kHz" : "%s %.3f kHz", prefix.c_str(), hz / 1000.0); }
    return formatText(whole ? "%s %.3f MHz" : "%s %.6f MHz", prefix.c_str(), hz / 1000000.0);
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
    // Saving the same frequency again updates that memory instead of adding
    // a duplicate.
    bookmark.name = memoryName(band >= 0 ? handheld::bands()[band].shortName : std::string(prefix), bookmark.frequency);
    // An FM station names itself: "RADIO XYZ 101.7".
    std::string station = rdsShown() ? rdsInfo().name : "";
    if (!station.empty()) {
        std::string mhz = formatText("%.3f", bookmark.frequency / 1000000.0);
        mhz.erase(mhz.find_last_not_of('0') + 1);
        if (mhz.back() == '.') { mhz.pop_back(); }
        bookmark.name = station + " " + mhz;
    }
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
    // By list, then by frequency: names sort 100 MHz before 88 MHz.
    std::stable_sort(bookmarks.begin(), bookmarks.end(), [](const FrequencyManagerBookmark& a, const FrequencyManagerBookmark& b) {
        return a.listName != b.listName ? a.listName < b.listName : a.frequency < b.frequency;
    });
    memoryLists.clear();
    for (const FrequencyManagerBookmark& bookmark : bookmarks) {
        if (memoryLists.empty() || memoryLists.back() != bookmark.listName) { memoryLists.push_back(bookmark.listName); }
    }
    if (std::find(memoryLists.begin(), memoryLists.end(), memoriesList) == memoryLists.end()) { memoriesList.clear(); }
}

int HandheldUI::memoryAtRow(int row) const {
    // Row 0 chooses the list whenever there are memories.
    row -= memoryLists.empty() ? 0 : 1;
    return row >= 0 && row < (int)memoryRows.size() ? memoryRows[row] : -1;
}

void HandheldUI::tuneMemory(int index) {
    if (!bookmarksAvailable || index < 0 || index >= (int)bookmarks.size()) { return; }
    stopScanner(false);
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
    if (screen == Screen::ScanAdjust && next != screen) { restoreScanAdjustment(); }
    if (forward && next != screen) {
        backTargets[(size_t)next] = screen;
        selections[(size_t)next] = 0;
    }
    if (next == Screen::Memories) {
        refreshBookmarks();
        pendingRemoveIndex = -1;
    }
    // Rescanning USB or audio devices is slow: once per menu opening.
    if (next == Screen::Source || next == Screen::Devices) { deviceNames = sourceControls.devices(); }
    if (next == Screen::Audio || next == Screen::AudioDevices) {
        audioOutput.refresh();
        audioDeviceNames = audioOutput.devices();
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
        int selected = selection();
        int index = memoryAtRow(selected);
        if (input.pressed(Action::Alt) && bookmarksAvailable && index >= 0) {
            // Deleting takes a second press on the same row within 2.5 s.
            double now = ImGui::GetTime();
            if (pendingRemoveIndex != selected || now > pendingRemoveUntil) {
                pendingRemoveIndex = selected;
                pendingRemoveUntil = now + 2.5;
                showToast("PRESS " + buttonLabel(handheld::Function::Filter) + " AGAIN TO DELETE " + bookmarks[index].name);
                return false;
            }
            pendingRemoveIndex = -1;
            FrequencyManagerBookmark removed = bookmarks[index];
            core::modComManager.callInterface(FREQUENCY_MANAGER, FREQUENCY_MANAGER_IFACE_REMOVE_BOOKMARK, &removed, nullptr);
            refreshBookmarks();
            showToast("REMOVED " + removed.name);
        }
    }
    else if (screen == Screen::ScanResults) {
        int row = selection() - 1; // first row is the ordering control
        if (row >= 0 && row < (int)scanResultRows.size()) {
            long long frequency = scanResultRows[row];
            if (input.pressed(Action::Alt)) { saveScanResult(frequency); }
            else if (input.pressed(Action::Favorite)) {
                scanActionFrequency = frequency;
                openScreen(Screen::ScanResultActions);
                return true;
            }
        }
    }
    return false;
}

void HandheldUI::handlePanelInput(const Panel& panel) {
    int count = (int)panel.items.size();
    int& selected = selection();
    int before = selected;
    moveSelection(input, selected, count);
    // The left stick scrolls long lists, faster the further it is pushed.
    float scroll = input.scrollAxis();
    if (scroll != 0.0f && count > 0) {
        menuScrollAccumulator += scroll * ImGui::GetIO().DeltaTime * (4.0 + 16.0 * std::abs(scroll));
        int rows = (int)menuScrollAccumulator;
        if (rows) {
            selected = std::clamp(selected + rows, 0, count - 1);
            menuScrollAccumulator -= rows;
        }
    }
    else { menuScrollAccumulator = 0.0; }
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
        case Screen::ScanResults: return scanResultsPanel();
        case Screen::ScanResultActions: return scanResultActionsPanel();
        case Screen::ScanAdvanced: return scanAdvancedPanel();
        case Screen::ScanAdjust: return scanAdjustPanel();
        case Screen::Source: return sourcePanel();
        case Screen::Audio: return audioPanel();
        case Screen::Display: return displayPanel();
        case Screen::Settings: return settingsPanel();
        case Screen::ExitConfirm: return exitPanel();
        case Screen::BiasTConfirm: return biasTPanel();
        case Screen::Devices: return devicesPanel();
        case Screen::AudioDevices: return audioDevicesPanel();
        case Screen::Recording: return recordingPanel();
        case Screen::Station: return stationPanel();
        case Screen::Controls: return controlsPanel();
        case Screen::ButtonMapping: return mappingPanel();
        case Screen::Shortcuts: return shortcutsPanel();
        case Screen::ControllerTest: return testPanel();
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
        { "Scanner", scanStatus(), {}, open(Screen::Scanner), true },
        { "Source", sigpath::sourceManager.getSelectedSourceName(), {}, open(Screen::Source), true },
        { "Audio", "", {}, open(Screen::Audio), true },
        { "Recording", recording.recording() ? "REC" : "", {}, open(Screen::Recording), true },
        { "Display", "", {}, open(Screen::Display), true },
        { "Controls", "", {}, open(Screen::Controls), true },
        { "Settings", "", {}, open(Screen::Settings), true },
        { "Receiver", playing ? "STOP" : "START", {}, [this]() {
            gui::mainWindow.setPlayState(!gui::mainWindow.isPlaying());
            showToast(gui::mainWindow.isPlaying() ? "RECEIVER STARTED" : "RECEIVER STOPPED");
        } },
    };
    if (!handheldOnly) {
        panel.items.push_back({ "Desktop UI", "SWITCH", {}, [this]() {
            setEnabled(false);
            showToast("DESKTOP UI - HOLD " + buttonLabel(handheld::Function::Menu) + " TO RETURN");
        } });
    }
    panel.items.push_back({ "Exit", "", {}, open(Screen::ExitConfirm), true });
    panel.hints = widgets::panelHints(!handheldOnly);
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
        // The choice also decides what the FM bands apply from now on.
        auto setStereo = [this](bool value) {
            radio.setStereo(value);
            fmStereo = value;
            saveSetting("handheldFmStereo", fmStereo);
        };
        panel.items.push_back({ "Stereo", onOff(radio.stereo()),
            [setStereo](int direction) { setStereo(direction > 0); },
            [this, setStereo]() { setStereo(!radio.stereo()); } });
        int deemphasis = radio.deemphasis();
        panel.items.push_back({ "De-emphasis", deemphasis ? formatText("%d us", deemphasis) : "OFF",
            [this](int direction) {
                // Brazil and the Americas use 75 us, Europe 50 us.
                static const int values[] = { 0, 50, 75 };
                int current = 0;
                for (int i = 0; i < 3; ++i) { if (values[i] == radio.deemphasis()) { current = i; } }
                radio.setDeemphasis(values[std::clamp(current + direction, 0, 2)]);
            }, {} });
        panel.items.push_back({ "RDS (station name)", onOff(radio.rds()),
            [this](int direction) { setRds(direction > 0); },
            [this]() { setRds(!radio.rds()); } });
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
    panel.hints = widgets::panelHints(!handheldOnly);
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
    else if (bookmarks.empty()) { panel.emptyText = "No memories yet. Press " + buttonLabel(handheld::Function::Memories) + " to save the current station."; }
    memoryRows.clear();
    for (int i = 0; i < (int)bookmarks.size(); ++i) {
        if (memoriesList.empty() || bookmarks[i].listName == memoriesList) { memoryRows.push_back(i); }
    }
    if (!memoryLists.empty()) {
        // Sweeps fill a list per band ("Scan FM"); left/right picks one.
        panel.items.push_back({ "List", memoriesList.empty() ? "ALL" : memoriesList, [this](int direction) {
            int count = (int)memoryLists.size() + 1;
            int position = (int)(std::find(memoryLists.begin(), memoryLists.end(), memoriesList) - memoryLists.begin());
            position = memoriesList.empty() ? count - 1 : position;
            position = (position + direction + count) % count;
            memoriesList = position == count - 1 ? "" : memoryLists[position];
            pendingRemoveIndex = -1;
        }, {} });
    }
    bool deleting = pendingRemoveIndex >= 0 && ImGui::GetTime() <= pendingRemoveUntil;
    for (int i : memoryRows) {
        bool marked = deleting && (int)panel.items.size() == pendingRemoveIndex;
        std::string value = marked ? buttonLabel(handheld::Function::Filter) + " TO DELETE" : widgets::formatFrequency(bookmarks[i].frequency);
        panel.items.push_back({ bookmarks[i].name, value, {}, [this, i]() { tuneMemory(i); } });
    }
    panel.hints = { { "A", "TUNE" }, { "Y", "SAVE" }, { "X X", "DELETE" }, { "B", "BACK" }, { "START", "CLOSE" } };
    return panel;
}

HandheldUI::Panel HandheldUI::scannerPanel() {
    Panel panel;
    panel.title = "SCANNER";
    panel.items.push_back({ "Profile", scanRangeName(), [this](int direction) {
        int count = (int)handheld::ScanPreset::Count;
        scanPreset = (handheld::ScanPreset)(((int)scanPreset + direction + count) % count);
    }, {} });
    panel.items.push_back({ scanActive() ? "Stop scanner" : "Sweep range", scanStatus(), {}, [this]() {
        if (scanActive()) { stopScanner(); }
        else { startScan(ScanTask::Sweep, 1, true); }
    } });
    panel.items.push_back({ "Seek next", "", {}, [this]() { startScan(ScanTask::Seek, 1, true); } });
    size_t visible = std::count_if(scanResults.begin(), scanResults.end(), [](const auto& result) { return !result.second.ignored; });
    panel.items.push_back({ "Temporary results", std::to_string(visible), {}, [this]() { openScreen(Screen::ScanResults); }, true });
    panel.items.push_back({ "Advanced", "", {}, [this]() { openScreen(Screen::ScanAdvanced); }, true });
    panel.hints = widgets::panelHints(true);
    return panel;
}

HandheldUI::Panel HandheldUI::scanAdvancedPanel() {
    Panel panel;
    panel.title = "SCANNER SETTINGS";
    ScanTask task = scanner.task();
    panel.items.push_back({ "Seek previous", "", {}, [this]() { startScan(ScanTask::Seek, -1, true); } });
    panel.items.push_back({ "Continuous scan", task == ScanTask::Scan ? (scanner.isPaused() ? "RESUME" : "PAUSE") : "START", {}, [this]() {
        if (scanner.task() != ScanTask::Scan) { startScan(ScanTask::Scan, 1, true); }
        else if (scanner.isPaused()) {
            scanner.resume();
            showToast("SCAN RESUMED");
        }
        else {
            scanner.pause();
            showToast("SCAN PAUSED");
        }
    } });
    if (scanPreset == handheld::ScanPreset::Custom ||
        (scanPreset == handheld::ScanPreset::CurrentBand && activeBand() < 0)) {
        panel.items.push_back({ "Start", widgets::formatFrequency(scannerStart), [this](int direction) {
            scannerStart = std::max(0.0, scannerStart + direction * scannerStep);
            saveSetting("handheldScannerStart", scannerStart);
            // Keep the range valid: raising Start past End drags End along.
            if (scannerEnd < scannerStart) {
                scannerEnd = scannerStart;
                saveSetting("handheldScannerEnd", scannerEnd);
            }
        }, {} });
        panel.items.push_back({ "End", widgets::formatFrequency(scannerEnd), [this](int direction) {
            scannerEnd = std::max(scannerStart, scannerEnd + direction * scannerStep);
            saveSetting("handheldScannerEnd", scannerEnd);
        }, {} });
        panel.items.push_back({ "Step", widgets::formatBandwidth(scannerStep), [this](int direction) {
            scannerStep = nextTuningStep(scannerStep, direction);
            saveSetting("handheldScannerStep", scannerStep);
        }, {} });
        panel.items.push_back({ "Mode", modeName(scannerMode), [this](int direction) {
            scannerMode = (scannerMode + direction + RADIO_IFACE_MODE_COUNT) % RADIO_IFACE_MODE_COUNT;
            saveSetting("handheldScannerMode", scannerMode);
        }, {} });
    }
    panel.items.push_back({ "Threshold", formatText("%.0f dB > noise", scannerThreshold), [this](int direction) {
        scannerThreshold = std::clamp(scannerThreshold + direction, 3.0f, 40.0f);
        saveSetting("handheldScannerThreshold", scannerThreshold);
    }, {} });
    panel.items.push_back({ "Settle time", formatText("%d ms", scannerSettleMs), [this](int direction) {
        scannerSettleMs = std::clamp(scannerSettleMs + direction * 50, 100, 2000);
        saveSetting("handheldScannerDwellMs", scannerSettleMs);
    }, {} });
    panel.items.push_back({ "Scan linger", formatText("%.1f s", scannerLingerMs / 1000.0f), [this](int direction) {
        scannerLingerMs = std::clamp(scannerLingerMs + direction * 500, 0, 30000);
        saveSetting("handheldScannerLingerMs", scannerLingerMs);
    }, {} });
    panel.hints = widgets::panelHints(true);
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
        int device = sourceControls.device();
        std::string name = device >= 0 && device < (int)deviceNames.size() ? deviceNames[device] : "NONE";
        panel.items.push_back({ "Device", name, {}, [this]() { openScreen(Screen::Devices); }, true });
    }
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
        // A pending choice is shown until the receiver restarts with it.
        double rate = pendingSampleRate > 0.0 ? pendingSampleRate : sourceControls.sampleRate();
        panel.items.push_back({ "Sample rate", sampleRateText(rate), [this](int direction) { changeSampleRate(direction); }, {} });
        panel.items.push_back({ "Tuner AGC", onOff(sourceControls.agc()),
            [this](int direction) { setTunerAgc(direction > 0); },
            [this]() { setTunerAgc(!sourceControls.agc()); } });
        panel.items.push_back({ "RF gain", gainText(sourceControls),
            [this](int direction) { changeGain(direction); }, {} });
        panel.items.push_back({ "PPM correction", formatText("%+d", sourceControls.ppm()),
            [this](int direction) { changePpm(direction); }, {} });
        panel.items.push_back({ "Bias-T (antenna power)", onOff(sourceControls.biasT()),
            [this](int direction) { requestBiasT(direction > 0); },
            [this]() { requestBiasT(!sourceControls.biasT()); } });
    }
    panel.hints = widgets::panelHints(!handheldOnly);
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
    if (audioOutput.available()) {
        int device = audioOutput.device();
        std::string name = device >= 0 && device < (int)audioDeviceNames.size() ? audioDeviceNames[device] : "NONE";
        panel.items.push_back({ "Output", name, {}, [this]() { openScreen(Screen::AudioDevices); }, true });
    }
    panel.hints = widgets::panelHints(!handheldOnly);
    return panel;
}

HandheldUI::Panel HandheldUI::devicesPanel() {
    Panel panel;
    panel.title = "RTL-SDR DEVICE";
    int current = sourceControls.device();
    for (int i = 0; i < (int)deviceNames.size(); ++i) {
        panel.items.push_back({ deviceNames[i], i == current ? "ACTIVE" : "", {}, [this, i]() {
            chooseDevice(i);
            goBack();
        } });
    }
    if (panel.items.empty()) { panel.emptyText = "No RTL-SDR found. Plug one in and open this menu again."; }
    panel.hints = { { "A", "USE" }, { "B", "BACK" }, { "START", "CLOSE" } };
    return panel;
}

HandheldUI::Panel HandheldUI::audioDevicesPanel() {
    Panel panel;
    panel.title = "AUDIO OUTPUT";
    int current = audioOutput.device();
    for (int i = 0; i < (int)audioDeviceNames.size(); ++i) {
        panel.items.push_back({ audioDeviceNames[i], i == current ? "ACTIVE" : "", {}, [this, i]() {
            audioOutput.setDevice(i);
            showToast("OUTPUT " + audioDeviceNames[i]);
            goBack();
        } });
    }
    if (panel.items.empty()) { panel.emptyText = "No audio output device found."; }
    panel.hints = { { "A", "USE" }, { "B", "BACK" }, { "START", "CLOSE" } };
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
        // Left/right turns it off or on, A fits the levels now.
        { "Auto level", onOff(autoLevel),
            [this](int direction) {
                autoLevel = direction > 0;
                autoLevelBand = -2;
                if (!autoLevel) { autoLevelStart = -1.0; }
                saveSetting("handheldAutoLevel", autoLevel);
            },
            [this]() {
                requestAutoLevel();
                showToast("ADJUSTING LEVELS");
            } },
    };
    if (!basicMode) {
        // Replaces the desktop's FFT size and Min/Max sliders.
        static const int FFT_SIZES[] = { 1024, 2048, 4096, 8192, 16384, 32768, 65536 };
        core::configManager.acquire();
        int fftSize = core::configManager.conf["fftSize"];
        core::configManager.release();
        panel.items.push_back({ "FFT size", formatText("%d", fftSize), [this, fftSize](int direction) {
            int index = 0;
            for (int i = 0; i < 7; ++i) {
                if (std::abs(FFT_SIZES[i] - fftSize) < std::abs(FFT_SIZES[index] - fftSize)) { index = i; }
            }
            int size = FFT_SIZES[std::clamp(index + direction, 0, 6)];
            sigpath::iqFrontEnd.setFFTSize(size);
            saveSetting("fftSize", size);
        }, {} });
        float top = gui::mainWindow.getFFTMax();
        float floor = gui::mainWindow.getFFTMin();
        panel.items.push_back({ "Level top", formatText("%.0f dB", top), [this, top, floor](int direction) {
            autoLevel = false;
            autoLevelStart = -1.0;
            saveSetting("handheldAutoLevel", autoLevel);
            gui::mainWindow.setFFTRange(floor, top + direction * 5.0f);
        }, {} });
        panel.items.push_back({ "Level floor", formatText("%.0f dB", floor), [this, top, floor](int direction) {
            autoLevel = false;
            autoLevelStart = -1.0;
            saveSetting("handheldAutoLevel", autoLevel);
            gui::mainWindow.setFFTRange(floor + direction * 5.0f, top);
        }, {} });
    }
    panel.hints = widgets::panelHints(!handheldOnly);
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
    };
    // Both only affect the sticks: pads without them have nothing to set.
    if (hasSticks || !handheldOnly) {
        panel.items.push_back(number("Stick deadzone", formatText("%.0f%%", deadzone * 100.0f), deadzone, 0.02f, 0.05f, 0.5f, "handheldDeadzone"));
        panel.items.push_back(number("Tune sensitivity", formatText("%.2fx", tuneSensitivity), tuneSensitivity, 0.25f, 0.25f, 4.0f, "handheldTuneSensitivity"));
    }
    // Without the desktop frontend there is no mouse to configure.
    if (handheldOnly) {
        panel.hints = widgets::panelHints(false);
        return panel;
    }
    panel.items.insert(panel.items.end(), {
        toggle("Virtual mouse", mouse.enabled, "handheldVirtualMouse"),
        number("Mouse sensitivity", formatText("%.2fx", mouse.sensitivity), mouse.sensitivity, 0.1f, 0.25f, 3.0f, "handheldMouseSensitivity"),
        number("Mouse deadzone", formatText("%.0f%%", mouse.deadzone * 100.0f), mouse.deadzone, 0.02f, 0.05f, 0.5f, "handheldMouseDeadzone"),
        number("Mouse acceleration", formatText("%.2fx", mouse.acceleration), mouse.acceleration, 0.1f, 0.5f, 2.5f, "handheldMouseAcceleration"),
        number("Cursor size", formatText("%.2fx", mouse.cursorSize), mouse.cursorSize, 0.1f, 0.6f, 2.0f, "handheldCursorSize"),
        toggle("Auto-hide cursor", mouse.autoHide, "handheldAutoHideCursor"),
        { "Desktop UI (or hold " + buttonLabel(handheld::Function::Menu) + ")", "SWITCH", {}, [this]() {
            setEnabled(false);
            showToast("DESKTOP UI - HOLD " + buttonLabel(handheld::Function::Menu) + " TO RETURN");
        } },
    });
    panel.hints = widgets::panelHints(true);
    return panel;
}

HandheldUI::Panel HandheldUI::exitPanel() {
    Panel panel;
    panel.title = "EXIT SDR++?";
    panel.items = {
        { "Keep listening", "CANCEL", {}, [this]() { goBack(); } },
        { "Close application", "EXIT", {}, [this]() {
            stopScanner(false);
            rememberBandFrequency();
            shutdown();
            gui::mainWindow.setPlayState(false);
            backend::requestExit();
        } },
    };
    panel.hints = { { "A", "SELECT" }, { "B", "CANCEL" } };
    return panel;
}

HandheldUI::Panel HandheldUI::biasTPanel() {
    Panel panel;
    panel.title = "ENABLE BIAS-T?";
    panel.note = "Bias-T puts 4.5 V on the antenna input to power an LNA or active antenna. "
        "It can damage an antenna or filter that shorts DC. Enable it only if your antenna needs power.";
    panel.items = {
        { "Keep it off", "CANCEL", {}, [this]() { goBack(); } },
        { "Power the antenna", "ENABLE", {}, [this]() {
            sourceControls.setBiasT(true);
            showToast(sourceControls.biasT() ? "BIAS-T ON" : "BIAS-T NOT AVAILABLE");
            goBack();
        } },
    };
    panel.hints = { { "A", "SELECT" }, { "B", "CANCEL" } };
    return panel;
}

// Panel hints are written with the default buttons: show the ones in use.
std::vector<widgets::Hint> HandheldUI::boundHints(std::vector<widgets::Hint> hints) const {
    using handheld::Function;
    std::string filter = buttonLabel(Function::Filter);
    for (widgets::Hint& hint : hints) {
        if (hint.key == "A") { hint.key = buttonLabel(Function::Confirm); }
        else if (hint.key == "B") { hint.key = buttonLabel(Function::Back); }
        else if (hint.key == "X") { hint.key = filter; }
        else if (hint.key == "X X") { hint.key = filter + " " + filter; }
        else if (hint.key == "Y") { hint.key = buttonLabel(Function::Memories); }
        else if (hint.key == "START") { hint.key = buttonLabel(Function::Menu); }
    }
    return hints;
}

std::vector<widgets::Hint> HandheldUI::mainHints() const {
    // Most important first: at large UI scales the last hints do not fit.
    using handheld::Function;
    std::string menu = buttonLabel(Function::Menu);
    std::string quick = buttonLabel(Function::Confirm);
    std::string back = buttonLabel(Function::Back);
    std::string memories = buttonLabel(Function::Memories);
    std::string filter = buttonLabel(Function::Filter);
    if (!handheldOnly) {
        std::vector<widgets::Hint> hints = { { menu, "MENU" }, { quick, "QUICK" } };
        hints.push_back(scanActive() ? widgets::Hint{ back, "STOP" } : widgets::Hint{ back + "+UP/DN", "SEEK" });
        hints.insert(hints.end(), { { memories, "MEMORIES" }, { filter, "FILTER" }, { "L1 L2", "VOLUME" }, { "HOLD " + menu, "DESKTOP" } });
        return hints;
    }
    std::string mouse = buttonLabel(Function::Mouse);
    if (input.mouseModeActive()) { return { { "R-STICK", "MOVE" }, { quick, "CLICK" }, { mouse + " / " + back, "MOUSE OFF" } }; }
    std::vector<widgets::Hint> hints = { { menu, "MENU" }, { quick, "QUICK" } };
    hints.push_back(scanActive() ? widgets::Hint{ back, "STOP" }
        : widgets::Hint{ buttonLabel(Function::SeekUp) + " " + buttonLabel(Function::SeekDown), "SEEK" });
    handheld::Chord record = input.controls().shortcuts[(int)handheld::Shortcut::Record];
    if (record.assigned()) {
        record.button = printed(record.button);
        record.modifier = printed(record.modifier);
        hints.push_back({ handheld::chordName(record), "REC" });
    }
    hints.insert(hints.end(), { { buttonLabel(Function::MemoryPrevious) + " " + buttonLabel(Function::MemoryNext), "MEMORY" },
        { buttonLabel(Function::Mute) + "+UP/DN", "ZOOM" }, { memories, "MEMORIES" }, { filter, "FILTER" } });
    if (hasSticks) { hints.insert(hints.end(), { { "R-STICK", "FINE / ZOOM" }, { mouse, "MOUSE" } }); }
    hints.push_back({ "HOLD " + menu, "SPECTRUM" });
    return hints;
}

// ---------------------------------------------------------------------------
// Drawing

void HandheldUI::draw() {
    float deltaTime = std::min(ImGui::GetIO().DeltaTime, 0.1f);
    radio.setInterfaceName(gui::mainWindow.getSelectedVFO());
    sourceControls.refresh();

    // Input for the screen that was visible when the frame started. A screen
    // opened by this frame's button press must not see the same press.
    Screen frameScreen = screen;
    if (screen == Screen::Main) {
        updateReceiverState(deltaTime);
    }
    else {
        analogTuneAccumulator = 0.0;
        fineTuneAccumulator = 0.0;
        Panel panel = buildPanel();
        bool backConsumed = screen == Screen::ControllerTest || handleScreenKeys();
        if (screen == frameScreen && screen != Screen::ControllerTest) { handlePanelInput(panel); }
        if (screen == frameScreen && !backConsumed && input.pressed(Action::Back)) { goBack(); }
        if (screen == frameScreen && screen != Screen::ControllerTest && input.tapped(Action::Menu)) {
            openScreen(Screen::Main, false);
        }
    }
    if (!enabled) { return; }
    updateBattery();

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
    drawMainView(layout, panelOpen, panelOpen ? boundHints(panel.hints) : mainHints());
    ImGui::End();
    ImGui::PopStyleVar(3);

    if (panelOpen) { drawPanel(layout, panel); }
    drawOverlay();
}

void HandheldUI::drawMainView(const widgets::Layout& layout, bool panelOpen, const std::vector<widgets::Hint>& hints) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImVec2 display = layout.display;
    if (spectrumOnly && !panelOpen) {
        drawSpectrum(layout, ImVec2(0.0f, 0.0f), display);
        if (recording.status().state != recording::Status::State::Idle) {
            ImVec2 centre(display.x - layout.px(22.0f), layout.px(22.0f));
            ImGui::GetForegroundDrawList()->AddCircleFilled(centre, layout.px(9.0f), IM_COL32(220, 40, 40, 255));
        }
        return;
    }
    float margin = layout.px(10.0f);
    float gap = layout.px(6.0f);
    float topHeight = layout.topBarHeight();
    float hintsHeight = showHints ? layout.hintsHeight() : 0.0f;
    // With a panel open, the readouts stay centred in the visible area.
    float contentRight = panelOpen ? display.x - layout.panelWidth() - layout.px(20.0f) : display.x;
    // Compact menus fill the screen; the top bar then carries the frequency
    // and nothing is drawn underneath (the spectrum costs CPU).
    bool menuOnly = panelOpen && layout.compact;

    drawTopBar(layout, ImVec2(0.0f, 0.0f), ImVec2(display.x, topHeight), menuOnly);

    if (!menuOnly) {
        float y = topHeight + gap;
        float frequencyHeight = layout.px(layout.compact ? 80.0f : 96.0f);
        widgets::drawFrequency(draw, layout, ImVec2(margin, y), ImVec2(contentRight - margin, y + frequencyHeight),
            gui::mainWindow.getTunedFrequency());
        y += frequencyHeight;

        // FM with RDS: station name and radiotext under the frequency.
        if (rdsShown()) {
            float rdsHeight = layout.px(34.0f);
            drawRdsLine(layout, ImVec2(margin, y), ImVec2(contentRight - margin, y + rdsHeight));
            y += rdsHeight;
        }

        float infoHeight = layout.px(40.0f);
        drawInfoRow(layout, ImVec2(margin, y), ImVec2(contentRight - margin, y + infoHeight));
        y += infoHeight + gap;

        float bottom = display.y - (showHints ? hintsHeight + gap : margin);
        drawSpectrum(layout, ImVec2(margin, y), ImVec2(display.x - margin, bottom));
    }

    if (showHints) {
        widgets::hintsBar(draw, layout, ImVec2(0.0f, display.y - hintsHeight), display, hints);
    }
}

void HandheldUI::drawTopBar(const widgets::Layout& layout, ImVec2 min, ImVec2 max, bool showFrequency) {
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
    // Volume belongs to the system, so only the states that explain silence
    // are shown.
    if (!audio || muted) {
        std::string silence = !audio ? "NO AUDIO" : "MUTE";
        float silenceWidth = widgets::textSize(text, silence).x;
        widgets::drawText(draw, text, ImVec2(right - silenceWidth, textY), widgets::COLOR_BAD, silence);
        right -= silenceWidth + layout.px(24.0f);
    }

    std::string mode = radio.available() ? radio.modeName() : "---";
    std::string frequency;
    if (showFrequency) {
        // kHz resolution unless the tuning needs Hz.
        long long hz = std::llround(gui::mainWindow.getTunedFrequency());
        frequency = hz >= 1000000
            ? formatText(hz % 1000 ? "%.6f MHz" : "%.3f MHz", hz / 1000000.0)
            : formatText(hz % 1000 ? "%.3f kHz" : "%.0f kHz", hz / 1000.0);
    }
    float snr = gui::waterfall.selectedVFOSNR;
    std::string snrText = formatText("SNR %.0f dB", snr);
    std::string percent = formatText("%d%%", battery.percent);

    // When the bar is too narrow, drop the battery percentage first, then the
    // SNR meter, then the battery icon.
    // Widths that change with the readings are reserved at their widest, so the
    // bar does not flicker between layouts.
    bool playing = gui::mainWindow.isPlaying();
    std::string state = playing ? "RX" : "STOPPED";
    std::string status = scanStatus();
    float leftWidth = layout.px(12.0f) + widgets::textSize(text, mode).x + layout.px(36.0f) +
        widgets::textSize(text, state).x + layout.px(16.0f);
    if (showFrequency) { leftWidth += widgets::textSize(text, frequency).x + layout.px(16.0f); }
    if (input.mouseModeActive()) { leftWidth += widgets::textSize(layout.small, "MOUSE").x + layout.px(36.0f); }
    if (!status.empty()) {
        leftWidth += std::max(widgets::textSize(layout.small, status).x, widgets::textSize(layout.small, "SWEEP 100%").x) + layout.px(40.0f);
    }
    // REC and its time: kept ahead of the readings when the bar is narrow.
    recording::Status record = recording.status();
    std::string recordText;
    if (record.state != recording::Status::State::Idle) {
        int seconds = (int)record.seconds;
        recordText = record.state == recording::Status::State::Finalizing ? std::string("SAVING")
            : seconds >= 3600 ? formatText("REC %d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60)
                              : formatText("REC %02d:%02d", seconds / 60, seconds % 60);
        leftWidth += widgets::textSize(layout.small, recordText).x + layout.px(36.0f);
    }
    float room = right - (min.x + leftWidth);
    float iconSpace = layout.px(57.0f);
    float percentSpace = widgets::textSize(text, "100%").x + layout.px(8.0f);
    float snrSpace = widgets::textSize(text, "SNR 88 dB").x + layout.px(154.0f);
    bool showIcon = battery.present;
    bool showSnr = showSMeter;
    bool showPercent = showIcon && iconSpace + percentSpace + (showSnr ? snrSpace : 0.0f) <= room;
    if (showSnr && (showIcon ? iconSpace : 0.0f) + snrSpace > room) {
        showSnr = false;
        showPercent = showIcon && iconSpace + percentSpace <= room;
    }
    if (showIcon && iconSpace > room) { showIcon = false; }

    if (showIcon) {
        ImU32 color = battery.charging ? widgets::COLOR_GOOD : (battery.percent <= 15 ? widgets::COLOR_BAD : widgets::COLOR_TEXT);
        float nub = layout.px(3.0f);
        ImVec2 size(layout.px(30.0f), layout.px(15.0f));
        ImVec2 bodyMin(right - nub - size.x, min.y + (height - size.y) * 0.5f);
        ImVec2 bodyMax(bodyMin.x + size.x, bodyMin.y + size.y);
        float border = std::max(1.0f, layout.px(2.0f));
        draw->AddRect(bodyMin, bodyMax, color, layout.px(3.0f), 0, border);
        draw->AddRectFilled(ImVec2(bodyMax.x, bodyMin.y + size.y * 0.3f), ImVec2(bodyMax.x + nub, bodyMax.y - size.y * 0.3f), color);
        float inset = border + std::max(1.0f, layout.px(1.0f));
        float fill = (size.x - 2.0f * inset) * battery.percent / 100.0f;
        draw->AddRectFilled(ImVec2(bodyMin.x + inset, bodyMin.y + inset), ImVec2(bodyMin.x + inset + fill, bodyMax.y - inset), color);
        if (battery.charging) {
            // Lightning bolt over the body.
            ImVec2 mid((bodyMin.x + bodyMax.x) * 0.5f, (bodyMin.y + bodyMax.y) * 0.5f);
            float w = layout.px(6.0f), h = size.y * 0.65f;
            draw->AddTriangleFilled(ImVec2(mid.x + w * 0.5f, mid.y - h), ImVec2(mid.x - w, mid.y + h * 0.15f), ImVec2(mid.x + w * 0.2f, mid.y + h * 0.15f), widgets::COLOR_TEXT);
            draw->AddTriangleFilled(ImVec2(mid.x - w * 0.5f, mid.y + h), ImVec2(mid.x + w, mid.y - h * 0.15f), ImVec2(mid.x - w * 0.2f, mid.y - h * 0.15f), widgets::COLOR_TEXT);
        }
        right = bodyMin.x;
        if (showPercent) {
            float percentWidth = widgets::textSize(text, percent).x;
            right -= percentWidth + layout.px(8.0f);
            widgets::drawText(draw, text, ImVec2(right, textY), color, percent);
        }
        right -= layout.px(24.0f);
    }

    if (showSnr) {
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
        float snrWidth = widgets::textSize(text, snrText).x;
        widgets::drawText(draw, text, ImVec2(right - snrWidth, textY), widgets::COLOR_TEXT, snrText);
        right -= snrWidth + layout.px(24.0f);
    }

    float x = min.x + layout.px(12.0f);
    x += widgets::drawChip(draw, layout, ImVec2(x, chipY), chipHeight, mode,
        widgets::COLOR_ACCENT, IM_COL32(6, 22, 30, 255)) + layout.px(12.0f);
    if (!recordText.empty()) {
        x += widgets::drawChip(draw, layout, ImVec2(x, chipY), chipHeight, recordText,
            IM_COL32(200, 36, 36, 255), IM_COL32(255, 255, 255, 255)) + layout.px(12.0f);
    }
    if (showFrequency) {
        widgets::drawText(draw, text, ImVec2(x, textY), widgets::COLOR_TEXT, frequency, right);
        x += widgets::textSize(text, frequency).x + layout.px(16.0f);
        std::string station = rdsShown() ? rdsInfo().name : "";
        if (!station.empty() && x + widgets::textSize(text, station).x <= right) {
            widgets::drawText(draw, text, ImVec2(x, textY), widgets::COLOR_ACCENT, station);
            x += widgets::textSize(text, station).x + layout.px(16.0f);
        }
    }
    if (input.mouseModeActive() && x + widgets::textSize(layout.small, "MOUSE").x + layout.px(24.0f) <= right) {
        x += widgets::drawChip(draw, layout, ImVec2(x, chipY), chipHeight, "MOUSE",
            widgets::COLOR_WARN, IM_COL32(40, 26, 0, 255)) + layout.px(12.0f);
    }
    // On a narrow bar the items that do not fit are left out.
    if (x + widgets::textSize(text, state).x <= right) {
        widgets::drawText(draw, text, ImVec2(x, textY), playing ? widgets::COLOR_GOOD : widgets::COLOR_TEXT_DIM, state);
        x += widgets::textSize(text, state).x + layout.px(16.0f);
    }
    if (!status.empty() && x + widgets::textSize(layout.small, status).x + layout.px(24.0f) <= right) {
        x += widgets::drawChip(draw, layout, ImVec2(x, chipY), chipHeight, status,
            widgets::COLOR_WARN, IM_COL32(40, 26, 0, 255)) + layout.px(16.0f);
    }
    std::string source = sigpath::sourceManager.getSelectedSourceName();
    if (source.empty()) { source = "NO SOURCE"; }
    // A compact bar has no room for a clipped name: all of it or nothing.
    bool fits = layout.compact ? x + widgets::textSize(text, source).x <= right : x < right;
    if (fits) {
        widgets::drawText(draw, text, ImVec2(x, textY), widgets::COLOR_TEXT_DIM, source, right);
    }
}

void HandheldUI::drawRdsLine(const widgets::Layout& layout, ImVec2 min, ImVec2 max) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    RadioRdsInfo info = rdsInfo();
    const widgets::TextStyle& nameStyle = layout.body;
    const widgets::TextStyle& textStyle = layout.small;
    float height = max.y - min.y;
    std::string name = info.name.empty() ? "RDS..." : info.name;
    float nameWidth = widgets::textSize(nameStyle, name).x;
    float available = max.x - min.x;
    float gap = layout.px(16.0f);

    // Without radiotext the name is centred under the frequency; with it,
    // the name leads and the text scrolls in the rest of the line.
    if (info.text.empty() || nameWidth + gap >= available) {
        float x = min.x + std::max(0.0f, (available - nameWidth) * 0.5f);
        widgets::drawText(draw, nameStyle, ImVec2(x, min.y + (height - nameStyle.size) * 0.5f),
            info.name.empty() ? widgets::COLOR_TEXT_DIM : widgets::COLOR_ACCENT, name, max.x);
        return;
    }
    float textWidth = widgets::textSize(textStyle, info.text).x;
    float textY = min.y + (height - textStyle.size) * 0.5f;
    // Both fit: centred as one line under the frequency.
    if (nameWidth + gap + textWidth <= available) {
        float x = min.x + (available - nameWidth - gap - textWidth) * 0.5f;
        widgets::drawText(draw, nameStyle, ImVec2(x, min.y + (height - nameStyle.size) * 0.5f), widgets::COLOR_ACCENT, name);
        widgets::drawText(draw, textStyle, ImVec2(x + nameWidth + gap, textY), widgets::COLOR_TEXT_DIM, info.text);
        return;
    }
    widgets::drawText(draw, nameStyle, ImVec2(min.x, min.y + (height - nameStyle.size) * 0.5f), widgets::COLOR_ACCENT, name);
    float textLeft = min.x + nameWidth + gap;
    float room = max.x - textLeft;
    // Scrolls at a reading pace and starts over after a pause.
    float speed = layout.px(40.0f);
    float travel = textWidth - room;
    float period = travel / speed + 3.0f;
    float phase = (float)std::fmod(ImGui::GetTime(), (double)period);
    float offset = std::clamp((phase - 1.5f) * speed, 0.0f, travel);
    draw->PushClipRect(ImVec2(textLeft, min.y), max, true);
    widgets::drawText(draw, textStyle, ImVec2(textLeft - offset, textY), widgets::COLOR_TEXT_DIM, info.text);
    draw->PopClipRect();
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
    // The band name is already a chip above, and there is no mouse to hover.
    gui::waterfall.bandplanStripHeight = layout.px(6.0f);
    gui::waterfall.waterfallVFOMarks = true;

    ImGui::SetCursorScreenPos(min);
    ImGui::BeginChild("HandheldSpectrum", ImVec2(max.x - min.x, height), false,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    // Frequency and level labels of the waterfall use the minimum text size.
    ImGui::PushFont(layout.spectrum.font);
    widgets::useTextStyle(layout.spectrum);
    if (!waterfallVisibilityApplied || appliedWaterfallVisible != showWaterfall) {
        if (showWaterfall) { gui::waterfall.showWaterfall(); }
        else { gui::waterfall.hideWaterfall(); }
        waterfallVisibilityApplied = true;
        appliedWaterfallVisible = showWaterfall;
    }
    // Inside the text style: a resize spaces the frequency labels by the current font.
    int desiredFFTHeight = showSpectrum ? (int)(height * (showWaterfall ? 0.5f : 1.0f)) : (int)(gui::waterfall.freqScaleHeight + 10.0f * style::uiScale);
    if (desiredFFTHeight != appliedFFTHeight) {
        gui::waterfall.setFFTHeight(desiredFFTHeight);
        appliedFFTHeight = desiredFFTHeight;
    }
    gui::waterfall.draw();
    ImGui::PopFont();
    ImGui::EndChild();
}

void HandheldUI::drawPanel(const widgets::Layout& layout, const Panel& panel) {
    float width = layout.panelWidth();
    float top = layout.topBarHeight() + layout.px(6.0f);
    float bottom = layout.display.y - (showHints ? layout.hintsHeight() : 0.0f) - layout.px(6.0f);
    // Right-aligned side panel; a compact panel spans the width anyway.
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

    if (!panel.note.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(widgets::COLOR_WARN));
        ImGui::PushTextWrapPos(pos.x + contentWidth - ImGui::GetWindowPos().x);
        ImGui::TextUnformatted(panel.note.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        ImGui::SetCursorScreenPos(ImVec2(pos.x, ImGui::GetCursorScreenPos().y + layout.px(12.0f)));
    }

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
    float bottom = layout.display.y - ((enabled && showHints) ? layout.hintsHeight() : 0.0f) - layout.px(24.0f);
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    // Draws one box above bottom and moves bottom to just over it.
    auto box = [&](const std::string& message, ImU32 border) {
        widgets::TextStyle text = layout.body;
        ImVec2 size = widgets::textSize(text, message);
        float paddingX = layout.px(24.0f);
        float paddingY = layout.px(12.0f);
        // Long messages shrink to fit a narrow screen.
        float room = layout.display.x - layout.px(20.0f) - paddingX * 2.0f;
        if (size.x > room && size.x > 0.0f) {
            text.size *= std::max(0.6f, room / size.x);
            size = widgets::textSize(text, message);
        }
        ImVec2 min((layout.display.x - size.x) * 0.5f - paddingX, bottom - size.y - paddingY * 2.0f);
        ImVec2 max(min.x + size.x + paddingX * 2.0f, bottom);
        draw->AddRectFilled(min, max, IM_COL32(15, 20, 25, 238), layout.px(10.0f));
        draw->AddRect(min, max, border, layout.px(10.0f), 0, std::max(1.0f, layout.px(2.0f)));
        widgets::drawText(draw, text, ImVec2(min.x + paddingX, min.y + paddingY), widgets::COLOR_TEXT, message);
        bottom = min.y - layout.px(8.0f);
    };
    if (!toast.empty() && ImGui::GetTime() < toastUntil) { box(toast, widgets::COLOR_ACCENT); }
    if (ImGui::GetTime() < batteryWarningUntil) { box(batteryWarning, widgets::COLOR_BAD); }
}
