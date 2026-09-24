#pragma once

#include "controller_input.h"
#include "handheld_widgets.h"
#include "radio_controls.h"
#include "source_controls.h"

#include <interfaces/frequency_manager.h>

#include <array>
#include <functional>
#include <map>
#include <string>
#include <vector>

class HandheldUI {
public:
    void init();
    // Called every frame by both frontends, before drawing.
    void processInput();
    void draw();
    // Virtual cursor and toast for the desktop frontend.
    void drawOverlay();
    bool isEnabled() const { return enabled; }
    void setEnabled(bool value, bool persist = true);

private:
    enum class Screen {
        Main,
        Quick,
        Menu,
        Bands,
        Radio,
        Memories,
        Scanner,
        Source,
        Audio,
        Display,
        Settings,
        ExitConfirm,
        Count
    };

    // One row of a side panel. Panels are rebuilt from live state every frame.
    struct MenuItem {
        std::string label;
        std::string value;
        std::function<void(int)> adjust; // D-pad left/right; empty if fixed
        std::function<void()> activate;  // A or click; empty means adjust(+1)
        bool submenu = false;
    };

    struct Panel {
        std::string title;
        std::vector<MenuItem> items;
        std::vector<handheld::widgets::Hint> hints;
        std::string emptyText;
    };

    void loadSettings();
    template <typename T>
    void saveSetting(const char* name, T value);

    // Receiver actions shared by the screens.
    void handleAudioButtons();
    void updateReceiverState(float deltaTime);
    void tuneSteps(int count);
    void changeStep(int direction);
    void changeMode(int direction);
    // wrap: X on the main screen cycles; the panel arrows stop at the ends.
    void changeBandwidth(int direction, bool wrap = false);
    void applyBand(int index);
    void rememberBandFrequency();
    int activeBand() const;
    std::string bandName() const;
    void setTunerAgc(bool value);
    void changeGain(int direction);
    void changeVolume(int direction);
    void toggleMute();
    void showToast(const std::string& message);

    // Scanner.
    void startScanner();
    void stopScanner();
    void toggleScannerHold();
    void scannerAdvance();
    void updateScanner();
    void saveCurrentAsBookmark(const char* prefix);

    // Memories (Frequency Manager bookmarks), cached between changes.
    void refreshBookmarks();
    void tuneMemory(int index);

    // Navigation between screens.
    void openScreen(Screen next, bool forward = true);
    void goBack();
    int& selection();
    bool handleScreenKeys();
    void handlePanelInput(const Panel& panel);

    // Panel models.
    Panel buildPanel();
    Panel menuPanel();
    Panel bandsPanel();
    Panel radioPanel(const char* title);
    Panel memoriesPanel();
    Panel scannerPanel();
    Panel sourcePanel();
    Panel audioPanel();
    Panel displayPanel();
    Panel settingsPanel();
    Panel exitPanel();
    std::vector<handheld::widgets::Hint> mainHints() const;

    // Drawing.
    void drawMainView(const handheld::widgets::Layout& layout, bool panelOpen, const std::vector<handheld::widgets::Hint>& hints);
    void drawTopBar(const handheld::widgets::Layout& layout, ImVec2 min, ImVec2 max);
    void drawInfoRow(const handheld::widgets::Layout& layout, ImVec2 min, ImVec2 max);
    void drawSpectrum(const handheld::widgets::Layout& layout, ImVec2 min, ImVec2 max);
    void drawPanel(const handheld::widgets::Layout& layout, const Panel& panel);
    void drawToast(const handheld::widgets::Layout& layout);

    std::string audioStreamName() const;

    handheld::ControllerInput input;
    handheld::RadioControls radio;
    handheld::SourceControls sourceControls;
    Screen screen = Screen::Main;
    std::array<int, (size_t)Screen::Count> selections{};
    std::array<Screen, (size_t)Screen::Count> backTargets{};
    bool scrollToSelection = true;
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
    // Index into handheld::bands(), -1 for none. Settings come from the band
    // once; later manual changes keep the band as the frequency range.
    int bandIndex = -1;
    // Generic RTL-SDR dongles need direct sampling (Q) for HF bands.
    bool hfDirectSampling = false;
    // Choice shown for each group row of the Bands menu.
    std::map<std::string, int> bandGroupChoice;
    double analogTuneAccumulator = 0.0;
    int loggedGamepadState = -1;
    bool gamepadHintShown = false;

    std::vector<FrequencyManagerBookmark> bookmarks;
    bool bookmarksAvailable = false;
    // X must be pressed twice to delete a memory.
    int pendingRemoveIndex = -1;
    double pendingRemoveUntil = 0.0;

    bool scannerRunning = false;
    bool scannerHolding = false;
    // After a resume the scanner only holds again once the signal has dropped
    // below the threshold, so it cannot stop twice on the same station.
    bool scannerArmed = true;
    double scannerStart = 88000000.0;
    double scannerEnd = 108000000.0;
    double scannerStep = 100000.0;
    int scannerDwellMs = 180;
    float scannerThreshold = 12.0f;
    int scannerMode = 1;
    double scannerNextAt = 0.0;

    std::string toast;
    double toastUntil = 0.0;
};
