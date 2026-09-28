#pragma once

#include "controller_input.h"
#include "handheld_widgets.h"
#include "radio_controls.h"
#include "scanner_engine.h"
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
        BiasTConfirm,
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
        // Shown under the title, e.g. a warning on a confirmation panel.
        std::string note;
    };

    void loadSettings();
    // Loads SDL gamepad mappings into GLFW and logs every joystick found.
    void setupGamepad();
    // Logs the display size and layout whenever it changes, and the frame
    // rate and CPU load once a minute, for reports from real devices.
    void logDisplayAndLoad();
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
    // restoreLast: return to where the band was last listened to; otherwise
    // its default frequency (first start).
    void applyBand(int index, bool restoreLast = true);
    void rememberBandFrequency();
    int activeBand() const;
    std::string bandName() const;
    void setTunerAgc(bool value);
    void changeGain(int direction);
    // The dongle only changes rate while stopped: the choice waits until the
    // D-pad is released, then the receiver restarts once.
    void changeSampleRate(int direction);
    void applyPendingSampleRate();
    void changePpm(int direction);
    // Turning bias-T on asks for confirmation first.
    void requestBiasT(bool value);
    // Handheld-only ports: right stick X in fractions of the tuning step,
    // right stick Y zooms the spectrum around the tuned channel.
    void fineTune(int count);
    void zoomSpectrum(float amount);
    void changeVolume(int direction);
    void toggleMute();
    void showToast(const std::string& message);

    // Scanner: seek, scan and band sweep run in the background, whatever
    // screen is open, and show their state in the top bar.
    handheld::ScanSettings scanSettings() const;
    std::string scanRangeName() const;
    void startScan(handheld::ScanEngine::Task task, int direction = 1);
    void stopScanner(bool announce = true);
    void updateScanner();
    void executeScanStep(const handheld::ScanEngine::Step& step);
    void saveSweepResults();
    // Silence the noise between stations while the scanner moves.
    void setScanMute(bool mute);
    std::string scanStatus() const;
    void saveCurrentAsBookmark(const char* prefix);
    std::string memoryName(const std::string& prefix, double frequency) const;

    // Memories (Frequency Manager bookmarks), cached between changes.
    void refreshBookmarks();
    void tuneMemory(int index);
    // Bookmark index shown on a Memories panel row, -1 for the list row.
    int memoryAtRow(int row) const;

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
    Panel biasTPanel();
    std::vector<handheld::widgets::Hint> mainHints() const;

    // Drawing.
    void drawMainView(const handheld::widgets::Layout& layout, bool panelOpen, const std::vector<handheld::widgets::Hint>& hints);
    // showFrequency: compact menus hide the large readout.
    void drawTopBar(const handheld::widgets::Layout& layout, ImVec2 min, ImVec2 max, bool showFrequency);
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
    // No desktop frontend and no virtual mouse (see handheldOnly in core.cpp).
    bool handheldOnly = false;
    // Handheld-only ports: HOLD START shows the spectrum alone, full screen.
    bool spectrumOnly = false;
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
    // Stereo on FM bands (off on slow handhelds, see core.cpp).
    bool fmStereo = true;
    // Choice shown for each group row of the Bands menu.
    std::map<std::string, int> bandGroupChoice;
    double analogTuneAccumulator = 0.0;
    double fineTuneAccumulator = 0.0;
    double pendingSampleRate = 0.0;
    double pendingSampleRateAt = 0.0;
    ImVec2 loggedDisplay = ImVec2(0.0f, 0.0f);
    double loadWindowStart = -1.0;
    double loadWindowCpu = 0.0;
    int loadWindowFrames = 0;
    int loggedGamepadState = -1;
    bool gamepadHintShown = false;

    std::vector<FrequencyManagerBookmark> bookmarks;
    bool bookmarksAvailable = false;
    // X must be pressed twice to delete a memory.
    int pendingRemoveIndex = -1;
    double pendingRemoveUntil = 0.0;

    // Memories panel: list shown ("" for all) and the bookmarks on its rows.
    std::string memoriesList;
    std::vector<std::string> memoryLists;
    std::vector<int> memoryRows;

    handheld::ScanEngine scanner;
    // Range used when the tuned frequency is outside every band.
    double scannerStart = 88000000.0;
    double scannerEnd = 108000000.0;
    double scannerStep = 100000.0;
    int scannerMode = 1;
    int scannerSettleMs = 250;
    int scannerLingerMs = 2000;
    float scannerThreshold = 10.0f;
    // Band the running task covers, for naming swept memories.
    int scanBand = -1;
    // The scanner muted the audio; saved, so a kill does not leave it muted.
    bool scanMuted = false;
    // Muting was toggled by hand during the current task.
    bool scanMuteDeclined = false;
    // The saved band is applied once, on the first start of a new install.
    bool bandInitialized = true;

    std::string toast;
    double toastUntil = 0.0;
};
