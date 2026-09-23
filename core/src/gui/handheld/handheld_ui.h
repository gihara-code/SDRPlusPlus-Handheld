#pragma once

#include "controller_input.h"
#include "radio_controls.h"
#include "source_controls.h"

#include <string>

class HandheldUI {
public:
    void init();
    void draw();
    bool isEnabled() const { return enabled; }
    void setEnabled(bool value, bool persist = true);

private:
    enum class Screen {
        Main,
        Quick,
        Menu,
        Radio,
        Presets,
        Scanner,
        Source,
        Audio,
        Display,
        Settings,
        ExitConfirm
    };

    void loadSettings();
    void saveSetting(const char* name, bool value);
    void saveSetting(const char* name, float value);
    void saveSetting(const char* name, double value);
    void saveSetting(const char* name, int value);
    void updateReceiverState(float deltaTime);
    void tuneSteps(int count);
    void changeStep(int direction);
    void changeMode(int direction);
    void changeBandwidth(int direction);
    void adjustQuickValue(int direction);
    void changeProfile(int direction);
    void applyProfile();
    void showToast(const std::string& message);

    void drawMain();
    void drawQuick();
    void drawMainMenu();
    void drawRadio();
    void drawPresets();
    void drawScanner();
    void drawSource();
    void drawAudio();
    void drawDisplay();
    void drawSettings();
    void drawExitConfirm();
    void drawTitle(const char* title);
    void drawToast();

    handheld::ControllerInput input;
    handheld::RadioControls radio;
    handheld::SourceControls sourceControls;
    Screen screen = Screen::Main;
    int selection = 0;
    int sourceSelection = 0;
    bool enabled = false;
    bool basicMode = true;
    bool showSpectrum = true;
    bool showWaterfall = true;
    bool showSMeter = true;
    bool showHints = true;
    bool waterfallVisibilityApplied = false;
    bool appliedWaterfallVisible = true;
    int appliedFFTHeight = -1;
    int desktopFFTHeight = 300;
    bool desktopWaterfallVisible = true;
    float fontScale = 1.0f;
    float deadzone = 0.18f;
    float tuneSensitivity = 1.0f;
    handheld::VirtualMouseConfig virtualMouseConfig;
    double tuningStep = 100000.0;
    int profileIndex = 0;
    double analogTuneAccumulator = 0.0;

    bool scannerRunning = false;
    bool scannerHolding = false;
    double scannerStart = 88000000.0;
    double scannerEnd = 108000000.0;
    double scannerStep = 100000.0;
    int scannerDwellMs = 180;
    float scannerThreshold = 12.0f;
    int scannerMode = 2;
    double scannerNextAt = 0.0;

    std::string toast;
    double toastUntil = 0.0;
};
