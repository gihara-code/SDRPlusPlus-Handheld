#include "handheld_ui.h"
#include "handheld_widgets.h"
#include "radio_profiles.h"

#include <backend.h>
#include <core.h>
#include <gui/gui.h>
#include <gui/style.h>
#include <signal_path/signal_path.h>
#include <interfaces/radio.h>
#include <interfaces/frequency_manager.h>
#include <utils/flog.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

using handheld::Action;

namespace {

constexpr double TUNING_STEPS[] = {
    1.0, 10.0, 50.0, 100.0, 500.0, 1000.0, 2500.0, 5000.0,
    6250.0, 8333.0, 10000.0, 12500.0, 25000.0, 50000.0, 100000.0,
    250000.0, 500000.0, 1000000.0
};

constexpr int TUNING_STEP_COUNT = sizeof(TUNING_STEPS) / sizeof(TUNING_STEPS[0]);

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

}

void HandheldUI::init() {
    loadSettings();
    if (core::args["handheld"].b()) { enabled = true; }
    if (core::args["desktop"].b()) { enabled = false; }
    // Focus is managed by ControllerInput. ImGui's own gamepad navigation
    // would claim L1/R1/L2/R2, which are volume and mouse buttons here.
    ImGui::GetIO().ConfigFlags &= ~(ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard);
    radio.setInterfaceName(gui::mainWindow.getSelectedVFO());
    sourceControls.refresh();
    if (radio.available()) { radio.setTuningStep((int)tuningStep); }
    // The radio and source modules restore their own saved state. Applying
    // the profile here would discard manual gain and filter changes.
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
    drawToast();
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
    profileIndex = core::configManager.conf["handheldRadioProfile"];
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
    profileIndex = std::clamp(profileIndex, 0, (int)handheld::radioProfiles().size() - 1);
}

void HandheldUI::saveSetting(const char* name, bool value) {
    core::configManager.acquire(); core::configManager.conf[name] = value; core::configManager.release(true);
}
void HandheldUI::saveSetting(const char* name, float value) {
    core::configManager.acquire(); core::configManager.conf[name] = value; core::configManager.release(true);
}
void HandheldUI::saveSetting(const char* name, double value) {
    core::configManager.acquire(); core::configManager.conf[name] = value; core::configManager.release(true);
}
void HandheldUI::saveSetting(const char* name, int value) {
    core::configManager.acquire(); core::configManager.conf[name] = value; core::configManager.release(true);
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
        selection = 0;
    }
    else {
        scannerRunning = false;
        scannerHolding = false;
        gui::waterfall.setFFTHeight(desktopFFTHeight);
        if (desktopWaterfallVisible) { gui::waterfall.showWaterfall(); }
        else { gui::waterfall.hideWaterfall(); }
        gui::mainWindow.lockWaterfallControls = false;
    }
    appliedFFTHeight = -1;
    waterfallVisibilityApplied = false;
}

void HandheldUI::markCustomProfile() {
    int custom = (int)handheld::radioProfiles().size() - 1;
    if (profileIndex == custom) { return; }
    profileIndex = custom;
    saveSetting("handheldRadioProfile", profileIndex);
}

void HandheldUI::setTunerAgc(bool value) {
    sourceControls.setAgc(value);
    markCustomProfile();
}

void HandheldUI::changeGain(int direction) {
    if (sourceControls.agc()) { return; }
    sourceControls.changeGain(direction);
    markCustomProfile();
}

void HandheldUI::scannerAdvance() {
    double next = gui::mainWindow.getTunedFrequency() + scannerStep;
    if (next > scannerEnd) { next = scannerStart; }
    gui::mainWindow.tuneTo(next);
    scannerNextAt = ImGui::GetTime() + scannerDwellMs / 1000.0;
}

void HandheldUI::showToast(const std::string& message) {
    toast = message;
    toastUntil = ImGui::GetTime() + 1.5;
}

void HandheldUI::tuneSteps(int count) {
    if (!count) { return; }
    double current = gui::mainWindow.getTunedFrequency();
    double next = std::round(current / tuningStep) * tuningStep + (count * tuningStep);
    gui::mainWindow.tuneTo(next);
}

void HandheldUI::changeStep(int direction) {
    if (!direction) { return; }
    tuningStep = nextTuningStep(tuningStep, direction);
    markCustomProfile();
    radio.setTuningStep((int)tuningStep);
    saveSetting("handheldStep", tuningStep);
    showToast("STEP " + handheld::widgets::formatBandwidth(tuningStep));
}

void HandheldUI::changeMode(int direction) {
    if (!direction || !radio.available()) { return; }
    int value = (radio.mode() + direction + RADIO_IFACE_MODE_COUNT) % RADIO_IFACE_MODE_COUNT;
    radio.setMode(value);
    markCustomProfile();
    tuningStep = std::max(1, radio.tuningStep());
    saveSetting("handheldStep", tuningStep);
    showToast("MODE " + radio.modeName());
}

void HandheldUI::changeBandwidth(int direction) {
    if (!direction || !radio.available()) { return; }
    std::vector<float> presets = radio.bandwidthPresets();
    if (presets.empty()) { return; }
    float current = radio.bandwidth();
    int nearest = 0;
    for (int i = 1; i < (int)presets.size(); ++i) {
        if (std::abs(presets[i] - current) < std::abs(presets[nearest] - current)) { nearest = i; }
    }
    nearest = std::clamp(nearest + direction, 0, (int)presets.size() - 1);
    radio.setBandwidth(presets[nearest]);
    markCustomProfile();
    showToast("BW " + handheld::widgets::formatBandwidth(radio.bandwidth()));
}

void HandheldUI::changeProfile(int direction) {
    if (!direction) { return; }
    profileIndex = std::clamp(profileIndex + direction, 0, (int)handheld::radioProfiles().size() - 1);
    saveSetting("handheldRadioProfile", profileIndex);
    applyProfile();
}

void HandheldUI::applyProfile() {
    const auto& profiles = handheld::radioProfiles();
    if (!radio.available() || profileIndex < 0 || profileIndex >= (int)profiles.size() - 1) { return; }
    const auto& profile = profiles[profileIndex];
    radio.setMode(profile.mode);
    tuningStep = profile.stepHz;
    radio.setTuningStep(profile.stepHz);
    radio.setBandwidth(profile.bandwidthHz);
    sourceControls.setAgc(profile.tunerAgc);
    saveSetting("handheldStep", tuningStep);
    showToast("PROFILE " + profile.name);
}

void HandheldUI::adjustQuickValue(int direction) {
    if (!direction) { return; }
    switch (selection) {
        case 0: changeMode(direction); break;
        case 1: changeStep(direction); break;
        case 2: changeBandwidth(direction); break;
        case 3: radio.setSquelchEnabled(direction > 0); break;
        case 4: radio.setSquelchLevel(std::clamp(radio.squelchLevel() + direction * 2.0f, -100.0f, 0.0f)); break;
        case 5:
            setTunerAgc(direction > 0);
            showToast(sourceControls.agc() ? "GAIN AUTO" : "GAIN MANUAL");
            break;
        case 6:
            if (!sourceControls.agc()) {
                changeGain(direction);
                char gain[48]; std::snprintf(gain, sizeof(gain), "GAIN %.1f dB", sourceControls.gainDb());
                showToast(gain);
            }
            break;
    }
}

void HandheldUI::handleAudioButtons() {
    std::string stream = gui::mainWindow.getSelectedVFO();
    if (stream.empty()) { stream = "Radio"; }
    if (!sigpath::sinkManager.streamExists(stream)) { return; }
    int volumeDirection = (input.repeated(Action::VolumeUp) ? 1 : 0) - (input.repeated(Action::VolumeDown) ? 1 : 0);
    if (volumeDirection) {
        sigpath::sinkManager.setStreamVolume(stream, sigpath::sinkManager.getStreamVolume(stream) + volumeDirection * 0.05f);
        char value[32];
        std::snprintf(value, sizeof(value), "VOLUME %.0f%%", sigpath::sinkManager.getStreamVolume(stream) * 100.0f);
        showToast(value);
    }
    if (input.pressed(Action::Mute)) {
        bool muted = !sigpath::sinkManager.getStreamMuted(stream);
        sigpath::sinkManager.setStreamMuted(stream, muted);
        showToast(muted ? "MUTED" : "AUDIO ON");
    }
}

void HandheldUI::updateReceiverState(float deltaTime) {
    radio.setInterfaceName(gui::mainWindow.getSelectedVFO());
    sourceControls.refresh();

    if (screen != Screen::Main) { return; }

    if (input.repeated(Action::Left)) { tuneSteps(-1); }
    if (input.repeated(Action::Right)) { tuneSteps(1); }
    if (input.repeated(Action::Up)) { changeStep(1); }
    if (input.repeated(Action::Down)) { changeStep(-1); }
    if (input.repeated(Action::StepDown)) { changeStep(-1); }
    if (input.repeated(Action::StepUp)) { changeStep(1); }
    if (input.pressed(Action::Alt)) { changeBandwidth(1); }
    if (input.pressed(Action::Favorite)) { screen = Screen::Presets; selection = 0; }
    if (input.pressed(Action::Confirm)) { screen = Screen::Quick; selection = 0; }
    if (input.tapped(Action::Menu)) { screen = Screen::Menu; selection = 0; }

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

void HandheldUI::draw() {
    float deltaTime = std::min(ImGui::GetIO().DeltaTime, 0.1f);
    updateReceiverState(deltaTime);

    ImVec2 display = ImGui::GetIO().DisplaySize;
    float screenScale = std::max(0.5f, display.y / 720.0f) * fontScale;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 5.0f));
    if (style::handheldFont) { ImGui::PushFont(style::handheldFont); }

    ImGui::Begin("Handheld UI", nullptr,
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::SetWindowFontScale(screenScale);

    switch (screen) {
        case Screen::Main: drawMain(); break;
        case Screen::Quick: drawQuick(); break;
        case Screen::Menu: drawMainMenu(); break;
        case Screen::Radio: drawRadio(); break;
        case Screen::Presets: drawPresets(); break;
        case Screen::Scanner: drawScanner(); break;
        case Screen::Source: drawSource(); break;
        case Screen::Audio: drawAudio(); break;
        case Screen::Display: drawDisplay(); break;
        case Screen::Settings: drawSettings(); break;
        case Screen::ExitConfirm: drawExitConfirm(); break;
    }
    drawOverlay();
    ImGui::End();

    if (style::handheldFont) { ImGui::PopFont(); }
    ImGui::PopStyleVar(2);
}

void HandheldUI::drawTitle(const char* title) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.28f, 0.85f, 1.0f, 1.0f));
    handheld::widgets::centeredText(title);
    ImGui::PopStyleColor();
    ImGui::Separator();
}

void HandheldUI::drawMain() {
    float scale = std::max(0.5f, ImGui::GetIO().DisplaySize.y / 720.0f);
    std::string stream = gui::mainWindow.getSelectedVFO();
    if (stream.empty()) { stream = "Radio"; }
    float volume = sigpath::sinkManager.streamExists(stream) ? sigpath::sinkManager.getStreamVolume(stream) : 0.0f;
    bool muted = sigpath::sinkManager.streamExists(stream) && sigpath::sinkManager.getStreamMuted(stream);

    ImGui::Text("%s", radio.modeName().c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("  %s", gui::mainWindow.isPlaying() ? "RX" : "STOPPED");
    ImGui::SameLine(ImGui::GetWindowWidth() * 0.71f);
    if (showSMeter) { ImGui::Text("SNR %+.1f dB", gui::waterfall.selectedVFOSNR); }
    ImGui::SameLine(ImGui::GetWindowWidth() * 0.88f);
    ImGui::Text("%s%.0f%%", muted ? "MUTE " : "VOL ", volume * 100.0f);

    std::string frequency = handheld::widgets::formatFrequency(gui::mainWindow.getTunedFrequency());
    if (style::handheldFrequencyFont) { ImGui::PushFont(style::handheldFrequencyFont); }
    ImGui::SetWindowFontScale(scale * fontScale);
    handheld::widgets::centeredText(frequency);
    if (style::handheldFrequencyFont) { ImGui::PopFont(); }
    ImGui::SetWindowFontScale(scale * fontScale);

    float footerHeight = showHints ? 43.0f * scale : 0.0f;
    float statusHeight = 48.0f * scale;
    float spectrumHeight = std::max(180.0f * scale, ImGui::GetContentRegionAvail().y - statusHeight - footerHeight - 7.0f);

    if (!waterfallVisibilityApplied || appliedWaterfallVisible != showWaterfall) {
        if (showWaterfall) { gui::waterfall.showWaterfall(); }
        else { gui::waterfall.hideWaterfall(); }
        waterfallVisibilityApplied = true;
        appliedWaterfallVisible = showWaterfall;
    }
    int desiredFFTHeight = showSpectrum ? (int)(spectrumHeight * (showWaterfall ? 0.52f : 1.0f)) : (int)(50.0f * style::uiScale);
    if (desiredFFTHeight != appliedFFTHeight) {
        gui::waterfall.setFFTHeight(desiredFFTHeight);
        appliedFFTHeight = desiredFFTHeight;
    }
    gui::mainWindow.lockWaterfallControls = input.inputMode() == handheld::InputMode::GamepadNavigation;
    ImGui::BeginChild("HandheldSpectrum", ImVec2(0, spectrumHeight), true, ImGuiWindowFlags_NoScrollbar);
    gui::waterfall.draw();
    ImGui::EndChild();

    ImGui::BeginChild("HandheldStatus", ImVec2(0, statusHeight), false, ImGuiWindowFlags_NoScrollbar);
    if (basicMode) {
        ImGui::Text("%s   BW %s   STEP %s", radio.modeName().c_str(),
            handheld::widgets::formatBandwidth(radio.bandwidth()).c_str(), handheld::widgets::formatBandwidth(tuningStep).c_str());
    }
    else {
        std::string agcStatus = sourceControls.available() ? (sourceControls.agc() ? "AUTO" : "MAN") : "N/A";
        ImGui::Text("%s   BW %s   STEP %s   AGC %s   SQ %s", radio.modeName().c_str(),
            handheld::widgets::formatBandwidth(radio.bandwidth()).c_str(), handheld::widgets::formatBandwidth(tuningStep).c_str(),
            agcStatus.c_str(), radio.squelchEnabled() ? "ON" : "OFF");
    }
    ImGui::EndChild();

    if (showHints) {
        handheld::widgets::footer("A QUICK   X BW   Y PRESETS   L1/L2 VOL   START MENU (HOLD: DESKTOP)", footerHeight);
    }
}

void HandheldUI::drawQuick() {
    drawTitle("QUICK RADIO CONTROLS");
    int itemCount = basicMode ? 3 : 7;
    moveSelection(input, selection, itemCount);
    adjustQuickValue(directionFromInput(input));
    auto activate = [&](int index) {
        selection = index;
        if (index == 3) { radio.setSquelchEnabled(!radio.squelchEnabled()); }
        else if (index == 5) { setTunerAgc(!sourceControls.agc()); }
        else { adjustQuickValue(1); }
    };
    if (input.pressed(Action::Confirm)) { activate(selection); }
    if (input.pressed(Action::Back) || input.tapped(Action::Menu)) { screen = Screen::Main; }

    float row = 59.0f * std::max(0.65f, ImGui::GetIO().DisplaySize.y / 720.0f);
    if (handheld::widgets::menuRow("Mode", radio.modeName(), selection == 0, row)) { activate(0); }
    if (handheld::widgets::menuRow("Tuning step", handheld::widgets::formatBandwidth(tuningStep), selection == 1, row)) { activate(1); }
    if (handheld::widgets::menuRow("Bandwidth", handheld::widgets::formatBandwidth(radio.bandwidth()), selection == 2, row)) { activate(2); }
    if (!basicMode) {
        if (handheld::widgets::menuRow("Squelch", onOff(radio.squelchEnabled()), selection == 3, row)) { activate(3); }
        char sq[32]; std::snprintf(sq, sizeof(sq), "%.0f dB", radio.squelchLevel());
        if (handheld::widgets::menuRow("Squelch level", sq, selection == 4, row)) { activate(4); }
        if (handheld::widgets::menuRow("Tuner AGC", sourceControls.available() ? onOff(sourceControls.agc()) : "N/A", selection == 5, row)) { activate(5); }
        char gain[32];
        if (!sourceControls.gainAvailable()) { std::snprintf(gain, sizeof(gain), "N/A"); }
        else if (sourceControls.agc()) { std::snprintf(gain, sizeof(gain), "AUTO"); }
        else { std::snprintf(gain, sizeof(gain), "%.1f dB", sourceControls.gainDb()); }
        if (handheld::widgets::menuRow("RF gain", gain, selection == 6, row)) { activate(6); }
    }
    handheld::widgets::footer("DPAD CHANGE   A SELECT   R2 CLICK   B BACK", 48.0f);
}

void HandheldUI::drawMainMenu() {
    static const char* entries[] = { "Radio", "Presets", "Scanner", "Source", "Audio", "Display", "Settings", "Start / Stop", "Exit" };
    constexpr int count = sizeof(entries) / sizeof(entries[0]);
    drawTitle("SDR++ HANDHELD");
    moveSelection(input, selection, count);
    if (input.pressed(Action::Back) || input.tapped(Action::Menu)) { screen = Screen::Main; return; }
    auto activate = [&](int index) {
        selection = index;
        if (index == 7) {
            gui::mainWindow.setPlayState(!gui::mainWindow.isPlaying());
            showToast(gui::mainWindow.isPlaying() ? "RECEIVER STARTED" : "RECEIVER STOPPED");
        }
        else if (index == 8) { screen = Screen::ExitConfirm; selection = 0; }
        else { screen = static_cast<Screen>((int)Screen::Radio + index); selection = 0; }
    };
    if (input.pressed(Action::Confirm)) { activate(selection); }
    float row = 52.0f * std::max(0.65f, ImGui::GetIO().DisplaySize.y / 720.0f);
    for (int i = 0; i < count; ++i) {
        std::string value;
        if (i == 7) { value = gui::mainWindow.isPlaying() ? "STOP" : "START"; }
        if (handheld::widgets::menuRow(entries[i], value, selection == i, row)) { activate(i); }
    }
}

void HandheldUI::drawRadio() {
    drawTitle("RADIO");
    int itemCount = basicMode ? 4 : 8;
    moveSelection(input, selection, itemCount);
    int direction = directionFromInput(input);
    if (selection == 0) { changeProfile(direction); }
    else if (direction) {
        int radioSelection = selection - 1;
        int savedSelection = selection;
        selection = radioSelection;
        adjustQuickValue(direction);
        selection = savedSelection;
    }
    auto activate = [&](int index) {
        selection = index;
        if (index == 0) { changeProfile(1); }
        else if (index == 4) { radio.setSquelchEnabled(!radio.squelchEnabled()); }
        else if (index == 6) { setTunerAgc(!sourceControls.agc()); }
        else {
            int savedSelection = selection;
            selection--;
            adjustQuickValue(1);
            selection = savedSelection;
        }
    };
    if (input.pressed(Action::Confirm)) { activate(selection); }
    if (input.pressed(Action::Back)) { screen = Screen::Menu; selection = 0; }
    float row = basicMode ? 78.0f : 52.0f;
    if (handheld::widgets::menuRow("Profile", handheld::radioProfiles()[profileIndex].name, selection == 0, row)) { activate(0); }
    if (handheld::widgets::menuRow("Demodulation", radio.modeName(), selection == 1, row)) { activate(1); }
    if (handheld::widgets::menuRow("Tuning step", handheld::widgets::formatBandwidth(tuningStep), selection == 2, row)) { activate(2); }
    if (handheld::widgets::menuRow("Filter bandwidth", handheld::widgets::formatBandwidth(radio.bandwidth()), selection == 3, row)) { activate(3); }
    if (!basicMode) {
        if (handheld::widgets::menuRow("Squelch", onOff(radio.squelchEnabled()), selection == 4, row)) { activate(4); }
        char value[32]; std::snprintf(value, sizeof(value), "%.0f dB", radio.squelchLevel());
        if (handheld::widgets::menuRow("Squelch level", value, selection == 5, row)) { activate(5); }
        if (handheld::widgets::menuRow("Tuner AGC", sourceControls.available() ? onOff(sourceControls.agc()) : "N/A", selection == 6, row)) { activate(6); }
        if (!sourceControls.gainAvailable()) { std::snprintf(value, sizeof(value), "N/A"); }
        else if (sourceControls.agc()) { std::snprintf(value, sizeof(value), "AUTO"); }
        else { std::snprintf(value, sizeof(value), "%.1f dB", sourceControls.gainDb()); }
        if (handheld::widgets::menuRow("RF gain", value, selection == 7, row)) { activate(7); }
    }
}

void HandheldUI::drawPresets() {
    drawTitle("PRESETS");
    const std::string interfaceName = "Frequency Manager";
    std::vector<FrequencyManagerBookmark> bookmarks;
    bool available = core::modComManager.interfaceExists(interfaceName) &&
        core::modComManager.getModuleName(interfaceName) == "frequency_manager";
    if (available) {
        core::modComManager.callInterface(interfaceName, FREQUENCY_MANAGER_IFACE_GET_BOOKMARKS, nullptr, &bookmarks);
    }
    auto tunePreset = [&](int index) {
        if (!available || index < 0 || index >= (int)bookmarks.size()) { return; }
        selection = index;
        core::modComManager.callInterface(interfaceName, FREQUENCY_MANAGER_IFACE_APPLY_BOOKMARK, &bookmarks[index], nullptr);
        gui::mainWindow.tuneTo(bookmarks[index].frequency);
        showToast("PRESET " + bookmarks[index].name);
    };
    moveSelection(input, selection, (int)bookmarks.size());
    if (input.pressed(Action::Back)) { screen = Screen::Menu; selection = 1; }
    if (available && input.pressed(Action::Confirm) && !bookmarks.empty()) {
        tunePreset(selection);
    }
    if (available && input.pressed(Action::Favorite)) {
        FrequencyManagerBookmark bookmark;
        bookmark.listName = "General";
        bookmark.frequency = gui::mainWindow.getTunedFrequency();
        bookmark.bandwidth = radio.bandwidth();
        bookmark.mode = radio.mode();
        char name[64];
        std::snprintf(name, sizeof(name), "Handheld %.6f MHz", bookmark.frequency / 1000000.0);
        bookmark.name = name;
        core::modComManager.callInterface(interfaceName, FREQUENCY_MANAGER_IFACE_ADD_BOOKMARK, &bookmark, nullptr);
        showToast("PRESET SAVED");
    }
    if (available && input.pressed(Action::Alt) && !bookmarks.empty()) {
        core::modComManager.callInterface(interfaceName, FREQUENCY_MANAGER_IFACE_REMOVE_BOOKMARK, &bookmarks[selection], nullptr);
        selection = std::max(0, selection - 1);
        showToast("PRESET REMOVED");
    }

    if (!available) {
        handheld::widgets::centeredText("Frequency Manager is not available");
    }
    else if (bookmarks.empty()) {
        handheld::widgets::centeredText("No presets. Press Y to save the current station.");
    }
    else {
        int first = std::max(0, selection - 6);
        int last = std::min((int)bookmarks.size(), first + 8);
        for (int i = first; i < last; ++i) {
            std::string label = bookmarks[i].listName + " / " + bookmarks[i].name;
            if (handheld::widgets::menuRow(label.c_str(), handheld::widgets::formatFrequency(bookmarks[i].frequency), selection == i, 58.0f)) { tunePreset(i); }
        }
    }
    handheld::widgets::footer("A TUNE   Y SAVE   X REMOVE   B BACK", 48.0f);
}

void HandheldUI::drawScanner() {
    drawTitle("SCANNER");
    constexpr int count = 7;
    moveSelection(input, selection, count);
    auto adjustValue = [&](int index, int direction) {
        selection = index;
        switch (index) {
            case 1:
                scannerStart = std::max(0.0, scannerStart + direction * scannerStep);
                saveSetting("handheldScannerStart", scannerStart);
                // Keep the range valid: raising Start past End drags End along.
                if (scannerEnd < scannerStart) {
                    scannerEnd = scannerStart;
                    saveSetting("handheldScannerEnd", scannerEnd);
                }
                break;
            case 2: scannerEnd = std::max(scannerStart, scannerEnd + direction * scannerStep); saveSetting("handheldScannerEnd", scannerEnd); break;
            case 3: scannerStep = nextTuningStep(scannerStep, direction); saveSetting("handheldScannerStep", scannerStep); break;
            case 4: scannerMode = (scannerMode + direction + RADIO_IFACE_MODE_COUNT) % RADIO_IFACE_MODE_COUNT; saveSetting("handheldScannerMode", scannerMode); break;
            case 5: scannerDwellMs = std::clamp(scannerDwellMs + direction * 20, 40, 2000); saveSetting("handheldScannerDwellMs", scannerDwellMs); break;
            case 6: scannerThreshold = std::clamp(scannerThreshold + direction, -20.0f, 80.0f); saveSetting("handheldScannerThreshold", scannerThreshold); break;
        }
    };
    auto activate = [&](int index) {
        selection = index;
        if (scannerRunning && index == 0 && scannerHolding) {
            // Leave the held station immediately; re-checking it first
            // would hold on the same signal again.
            scannerHolding = false;
            scannerArmed = false;
            scannerAdvance();
            showToast("SCAN RESUMED");
        }
        else if (scannerRunning && index == 0) {
            scannerHolding = true;
            showToast("SCAN HOLD");
        }
        else if (index == 0) {
            scannerRunning = true;
            scannerHolding = false;
            scannerArmed = true;
            radio.setMode(scannerMode);
            gui::mainWindow.tuneTo(scannerStart);
            scannerNextAt = ImGui::GetTime() + scannerDwellMs / 1000.0;
        }
        else { adjustValue(index, 1); }
    };
    int direction = directionFromInput(input);
    if (direction) { adjustValue(selection, direction); }
    if (input.pressed(Action::Confirm)) { activate(selection); }
    if (input.pressed(Action::Alt) && scannerRunning) {
        const std::string interfaceName = "Frequency Manager";
        if (core::modComManager.interfaceExists(interfaceName)) {
            FrequencyManagerBookmark bookmark;
            bookmark.listName = "General";
            bookmark.frequency = gui::mainWindow.getTunedFrequency();
            bookmark.bandwidth = radio.bandwidth();
            bookmark.mode = radio.mode();
            char name[64]; std::snprintf(name, sizeof(name), "Scan %.6f MHz", bookmark.frequency / 1000000.0);
            bookmark.name = name;
            core::modComManager.callInterface(interfaceName, FREQUENCY_MANAGER_IFACE_ADD_BOOKMARK, &bookmark, nullptr);
            showToast("SCAN FREQUENCY SAVED");
        }
    }
    if (input.pressed(Action::Back)) {
        if (scannerRunning) {
            scannerRunning = false;
            scannerHolding = false;
            showToast("SCAN STOPPED");
        }
        else { screen = Screen::Menu; selection = 2; }
    }

    if (scannerRunning && !scannerHolding && ImGui::GetTime() >= scannerNextAt) {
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

    static const char* modeNames[] = { "NFM", "WFM", "AM", "DSB", "USB", "CW", "LSB", "RAW" };
    float row = 53.0f;
    if (handheld::widgets::menuRow("State", scannerRunning ? (scannerHolding ? "HOLD" : "SCANNING") : "STOPPED", selection == 0, row)) { activate(0); }
    if (handheld::widgets::menuRow("Start", handheld::widgets::formatFrequency(scannerStart), selection == 1, row)) { activate(1); }
    if (handheld::widgets::menuRow("End", handheld::widgets::formatFrequency(scannerEnd), selection == 2, row)) { activate(2); }
    if (handheld::widgets::menuRow("Step", handheld::widgets::formatBandwidth(scannerStep), selection == 3, row)) { activate(3); }
    if (handheld::widgets::menuRow("Mode", modeNames[std::clamp(scannerMode, 0, RADIO_IFACE_MODE_COUNT - 1)], selection == 4, row)) { activate(4); }
    if (handheld::widgets::menuRow("Dwell", std::to_string(scannerDwellMs) + " ms", selection == 5, row)) { activate(5); }
    char threshold[32]; std::snprintf(threshold, sizeof(threshold), "%.0f dB SNR", scannerThreshold);
    if (handheld::widgets::menuRow("Threshold", threshold, selection == 6, row)) { activate(6); }
    handheld::widgets::footer(scannerRunning ? "A HOLD/RESUME   X SAVE   B STOP" : "A START   B BACK", 48.0f);
}

void HandheldUI::drawSource() {
    drawTitle("SOURCE");
    std::vector<std::string> names = sigpath::sourceManager.getSourceNames();
    int advancedItems = (!basicMode && sourceControls.available()) ? 3 : 0;
    moveSelection(input, sourceSelection, (int)names.size() + advancedItems);
    auto adjustControl = [&](int index, int direction) {
        sourceSelection = index;
        if (index < (int)names.size()) { return; }
        int control = index - names.size();
        if (control == 0 && gui::mainWindow.isPlaying()) { showToast("STOP RECEIVER TO CHANGE SAMPLE RATE"); }
        else if (control == 0) { sourceControls.changeSampleRate(direction); }
        else if (control == 1) { setTunerAgc(direction > 0); }
        else if (control == 2) { changeGain(direction); }
    };
    auto activate = [&](int index) {
        sourceSelection = index;
        if (index < (int)names.size()) {
            if (gui::mainWindow.isPlaying()) { showToast("STOP RECEIVER TO CHANGE SOURCE"); }
            else {
                sigpath::sourceManager.selectSource(names[index]);
                core::configManager.acquire(); core::configManager.conf["source"] = names[index]; core::configManager.release(true);
                showToast("SOURCE " + names[index]);
            }
        }
        else if (index == (int)names.size() + 1) { setTunerAgc(!sourceControls.agc()); }
        else { adjustControl(index, 1); }
    };
    int direction = directionFromInput(input);
    if (direction) { adjustControl(sourceSelection, direction); }
    if (input.pressed(Action::Back)) { screen = Screen::Menu; selection = 3; }
    if (input.pressed(Action::Confirm)) { activate(sourceSelection); }
    std::string current = sigpath::sourceManager.getSelectedSourceName();
    float row = names.size() > 8 ? 50.0f : 62.0f;
    for (int i = 0; i < (int)names.size(); ++i) {
        if (handheld::widgets::menuRow(names[i].c_str(), names[i] == current ? "ACTIVE" : "", sourceSelection == i, row)) { activate(i); }
    }
    if (names.empty()) { handheld::widgets::centeredText("No source module is available"); }
    if (advancedItems) {
        char value[48];
        double rate = sourceControls.sampleRate();
        if (rate >= 1000000.0) { std::snprintf(value, sizeof(value), "%.3f MS/s", rate / 1000000.0); }
        else { std::snprintf(value, sizeof(value), "%.0f kS/s", rate / 1000.0); }
        if (handheld::widgets::menuRow("Sample rate", value, sourceSelection == (int)names.size(), row)) { activate(names.size()); }
        if (handheld::widgets::menuRow("Tuner AGC", onOff(sourceControls.agc()), sourceSelection == (int)names.size() + 1, row)) { activate(names.size() + 1); }
        if (!sourceControls.gainAvailable()) { std::snprintf(value, sizeof(value), "N/A"); }
        else if (sourceControls.agc()) { std::snprintf(value, sizeof(value), "AUTO"); }
        else { std::snprintf(value, sizeof(value), "%.1f dB", sourceControls.gainDb()); }
        if (handheld::widgets::menuRow("RF gain", value, sourceSelection == (int)names.size() + 2, row)) { activate(names.size() + 2); }
    }
}

void HandheldUI::drawAudio() {
    drawTitle("AUDIO");
    std::string stream = gui::mainWindow.getSelectedVFO(); if (stream.empty()) { stream = "Radio"; }
    bool available = sigpath::sinkManager.streamExists(stream);
    moveSelection(input, selection, 2);
    auto activate = [&](int index) {
        selection = index;
        if (!available) { return; }
        if (index == 0) { sigpath::sinkManager.setStreamVolume(stream, sigpath::sinkManager.getStreamVolume(stream) + 0.05f); }
        else { sigpath::sinkManager.setStreamMuted(stream, !sigpath::sinkManager.getStreamMuted(stream)); }
    };
    int direction = directionFromInput(input);
    if (available && direction && selection == 0) {
        sigpath::sinkManager.setStreamVolume(stream, sigpath::sinkManager.getStreamVolume(stream) + direction * 0.05f);
    }
    if (input.pressed(Action::Confirm)) { activate(selection); }
    if (input.pressed(Action::Back)) { screen = Screen::Menu; selection = 4; }
    char volume[32]; std::snprintf(volume, sizeof(volume), "%.0f%%", available ? sigpath::sinkManager.getStreamVolume(stream) * 100.0f : 0.0f);
    if (handheld::widgets::menuRow("Volume", volume, selection == 0, 90.0f)) { activate(0); }
    if (handheld::widgets::menuRow("Mute", available ? onOff(sigpath::sinkManager.getStreamMuted(stream)) : "N/A", selection == 1, 90.0f)) { activate(1); }
}

void HandheldUI::drawDisplay() {
    drawTitle("DISPLAY");
    moveSelection(input, selection, 4);
    auto changeValue = [&](int index, bool toggle, bool value) {
        selection = index;
        switch (index) {
            case 0: showSpectrum = toggle ? !showSpectrum : value; saveSetting("handheldShowSpectrum", showSpectrum); break;
            case 1: showWaterfall = toggle ? !showWaterfall : value; saveSetting("handheldShowWaterfall", showWaterfall); break;
            case 2: showSMeter = toggle ? !showSMeter : value; saveSetting("handheldShowSMeter", showSMeter); break;
            case 3: showHints = toggle ? !showHints : value; saveSetting("handheldShowHints", showHints); break;
        }
    };
    if (input.pressed(Action::Confirm) || directionFromInput(input)) {
        changeValue(selection, input.pressed(Action::Confirm), directionFromInput(input) > 0);
    }
    if (input.pressed(Action::Back)) { screen = Screen::Menu; selection = 5; }
    if (handheld::widgets::menuRow("Spectrum", onOff(showSpectrum), selection == 0, 82.0f)) { changeValue(0, true, false); }
    if (handheld::widgets::menuRow("Waterfall", onOff(showWaterfall), selection == 1, 82.0f)) { changeValue(1, true, false); }
    if (handheld::widgets::menuRow("SNR meter", onOff(showSMeter), selection == 2, 82.0f)) { changeValue(2, true, false); }
    if (handheld::widgets::menuRow("Button hints", onOff(showHints), selection == 3, 82.0f)) { changeValue(3, true, false); }
}

void HandheldUI::drawSettings() {
    drawTitle("SETTINGS");
    constexpr int count = 11;
    moveSelection(input, selection, count);
    auto changeValue = [&](int index, int direction, bool activate) {
        selection = index;
        switch (index) {
            case 0:
                basicMode = activate ? !basicMode : direction < 0;
                saveSetting("handheldBasicMode", basicMode);
                break;
            case 1:
                fontScale = std::clamp(fontScale + direction * 0.05f, 0.75f, 1.5f);
                saveSetting("handheldFontScale", fontScale);
                break;
            case 2:
                deadzone = std::clamp(deadzone + direction * 0.02f, 0.05f, 0.5f);
                saveSetting("handheldDeadzone", deadzone);
                break;
            case 3:
                tuneSensitivity = std::clamp(tuneSensitivity + direction * 0.25f, 0.25f, 4.0f);
                saveSetting("handheldTuneSensitivity", tuneSensitivity);
                break;
            case 4:
                virtualMouseConfig.enabled = activate ? !virtualMouseConfig.enabled : direction > 0;
                saveSetting("handheldVirtualMouse", virtualMouseConfig.enabled);
                break;
            case 5:
                virtualMouseConfig.sensitivity = std::clamp(virtualMouseConfig.sensitivity + direction * 0.1f, 0.25f, 3.0f);
                saveSetting("handheldMouseSensitivity", virtualMouseConfig.sensitivity);
                break;
            case 6:
                virtualMouseConfig.deadzone = std::clamp(virtualMouseConfig.deadzone + direction * 0.02f, 0.05f, 0.5f);
                saveSetting("handheldMouseDeadzone", virtualMouseConfig.deadzone);
                break;
            case 7:
                virtualMouseConfig.acceleration = std::clamp(virtualMouseConfig.acceleration + direction * 0.1f, 0.5f, 2.5f);
                saveSetting("handheldMouseAcceleration", virtualMouseConfig.acceleration);
                break;
            case 8:
                virtualMouseConfig.cursorSize = std::clamp(virtualMouseConfig.cursorSize + direction * 0.1f, 0.6f, 2.0f);
                saveSetting("handheldCursorSize", virtualMouseConfig.cursorSize);
                break;
            case 9:
                virtualMouseConfig.autoHide = activate ? !virtualMouseConfig.autoHide : direction > 0;
                saveSetting("handheldAutoHideCursor", virtualMouseConfig.autoHide);
                break;
            case 10:
                if (activate) {
                    setEnabled(false);
                    showToast("DESKTOP UI - HOLD START TO RETURN");
                }
                break;
        }
    };
    int direction = directionFromInput(input);
    if (direction) { changeValue(selection, direction, false); }
    if (input.pressed(Action::Confirm)) { changeValue(selection, 1, true); }
    if (input.pressed(Action::Back)) { screen = Screen::Menu; selection = 6; }
    char value[32];
    constexpr float row = 48.0f;
    if (handheld::widgets::menuRow("Profile", basicMode ? "BASIC" : "ADVANCED", selection == 0, row)) { changeValue(0, 1, true); }
    std::snprintf(value, sizeof(value), "%.0f%%", fontScale * 100.0f);
    if (handheld::widgets::menuRow("Font scale", value, selection == 1, row)) { changeValue(1, 1, true); }
    std::snprintf(value, sizeof(value), "%.0f%%", deadzone * 100.0f);
    if (handheld::widgets::menuRow("Stick deadzone", value, selection == 2, row)) { changeValue(2, 1, true); }
    std::snprintf(value, sizeof(value), "%.2fx", tuneSensitivity);
    if (handheld::widgets::menuRow("Tune sensitivity", value, selection == 3, row)) { changeValue(3, 1, true); }
    if (handheld::widgets::menuRow("Virtual mouse", onOff(virtualMouseConfig.enabled), selection == 4, row)) { changeValue(4, 1, true); }
    std::snprintf(value, sizeof(value), "%.2fx", virtualMouseConfig.sensitivity);
    if (handheld::widgets::menuRow("Mouse sensitivity", value, selection == 5, row)) { changeValue(5, 1, true); }
    std::snprintf(value, sizeof(value), "%.0f%%", virtualMouseConfig.deadzone * 100.0f);
    if (handheld::widgets::menuRow("Mouse deadzone", value, selection == 6, row)) { changeValue(6, 1, true); }
    std::snprintf(value, sizeof(value), "%.2fx", virtualMouseConfig.acceleration);
    if (handheld::widgets::menuRow("Mouse acceleration", value, selection == 7, row)) { changeValue(7, 1, true); }
    std::snprintf(value, sizeof(value), "%.2fx", virtualMouseConfig.cursorSize);
    if (handheld::widgets::menuRow("Cursor size", value, selection == 8, row)) { changeValue(8, 1, true); }
    if (handheld::widgets::menuRow("Auto-hide cursor", onOff(virtualMouseConfig.autoHide), selection == 9, row)) { changeValue(9, 1, true); }
    if (handheld::widgets::menuRow("Desktop UI (or hold START)", "SWITCH", selection == 10, row)) { changeValue(10, 1, true); }
}

void HandheldUI::drawExitConfirm() {
    drawTitle("EXIT SDR++?");
    moveSelection(input, selection, 2);
    auto activate = [&](int index) {
        selection = index;
        if (index == 0) { screen = Screen::Menu; selection = 8; }
        else { gui::mainWindow.setPlayState(false); backend::requestExit(); }
    };
    if (input.pressed(Action::Back)) { screen = Screen::Menu; selection = 8; }
    if (input.pressed(Action::Confirm)) { activate(selection); }
    ImGui::Dummy(ImVec2(0, 110));
    if (handheld::widgets::menuRow("Keep listening", "CANCEL", selection == 0, 90.0f)) { activate(0); }
    if (handheld::widgets::menuRow("Close application", "EXIT", selection == 1, 90.0f)) { activate(1); }
}

void HandheldUI::drawToast() {
    if (toast.empty() || ImGui::GetTime() >= toastUntil) { return; }
    ImVec2 display = ImGui::GetIO().DisplaySize;
    ImVec2 size = ImGui::CalcTextSize(toast.c_str());
    ImVec2 min((display.x - size.x) * 0.5f - 24.0f, display.y * 0.13f);
    ImVec2 max(min.x + size.x + 48.0f, min.y + size.y + 22.0f);
    ImGui::GetForegroundDrawList()->AddRectFilled(min, max, IM_COL32(15, 20, 25, 235), 8.0f);
    ImGui::GetForegroundDrawList()->AddRect(min, max, IM_COL32(80, 210, 255, 255), 8.0f);
    ImGui::GetForegroundDrawList()->AddText(ImVec2(min.x + 24.0f, min.y + 11.0f), IM_COL32_WHITE, toast.c_str());
}
