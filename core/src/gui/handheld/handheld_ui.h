#pragma once

#include "audio_output_controls.h"
#include "battery.h"
#include "controller_input.h"
#include "handheld_widgets.h"
#include "radio_controls.h"
#include "recording_ui.h"
#include "scanner_engine.h"
#include "source_controls.h"

#include <interfaces/frequency_manager.h>

#include <array>
#include <functional>
#include <map>
#include <optional>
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
    // Finishes a recording before the program goes away.
    void shutdown();

private:
    enum class Screen {
        Main,
        Quick,
        Menu,
        Bands,
        Radio,
        Memories,
        Scanner,
        ScanResults,
        ScanResultActions,
        ScanAdvanced,
        ScanAdjust,
        Source,
        Audio,
        Display,
        Settings,
        ExitConfirm,
        BiasTConfirm,
        // Pickers opened from Source and Audio.
        Devices,
        AudioDevices,
        Recording,
        Station,
        Controls,
        ButtonMapping,
        Shortcuts,
        ControllerTest,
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
    // One-time changes for settings saved by an older version (handheld only).
    void migrateSettings();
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
    // Handheld only: L1/L2 walk the memories of the list chosen in
    // Memories, by frequency, wrapping at the ends.
    void stepMemory(int direction);
    // Stops the receiver if needed, switches dongle and restarts it.
    void chooseDevice(int index);
    // RDS: resets the decoder after a retune and hides the radio module's own
    // box on the spectrum. SDRPP_HANDHELD_FAKE_RDS="NAME|text" (screenshots)
    // stands in for received data.
    void updateRds();
    RadioRdsInfo rdsInfo() const;
    bool rdsShown() const;
    void setRds(bool value);
    void drawRdsLine(const handheld::widgets::Layout& layout, ImVec2 min, ImVec2 max);
    void changeVolume(int direction);
    void toggleMute();
    void showToast(const std::string& message);
    void updateBattery();
    // Fits the color and graph levels to the noise and signals on screen.
    void updateAutoLevel();
    void requestAutoLevel();

    // Scanner: seek, scan and band sweep run in the background, whatever
    // screen is open, and show their state in the top bar.
    handheld::ScanSettings scanSettings(int band, bool preset) const;
    std::string scanRangeName() const;
    void startScan(handheld::ScanEngine::Task task, int direction = 1, bool preset = false);
    void startSweepSegment();
    void applyScanBand(int band);
    void startNextScanBand();
    void restoreSeekReception();
    void stopScanner(bool announce = true);
    bool scanActive() const { return scanner.running() || scanMonitoring; }
    void updateScanner();
    void executeScanStep(const handheld::ScanEngine::Step& step);
    void restoreSweepReception();
    void collectSweepResults();
    void listenToScanResult(long long frequency, bool monitoring = false);
    void saveScanResult(long long frequency);
    void updateScanMonitoring();
    void startScanMonitoring();
    void startScanAdjustment(long long frequency);
    void updateScanAdjustment();
    void restoreScanAdjustment();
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
    Panel scanResultsPanel();
    Panel scanResultActionsPanel();
    Panel scanAdvancedPanel();
    Panel scanAdjustPanel();
    Panel sourcePanel();
    Panel audioPanel();
    Panel displayPanel();
    Panel settingsPanel();
    Panel exitPanel();
    Panel biasTPanel();
    Panel devicesPanel();
    Panel audioDevicesPanel();
    std::vector<handheld::widgets::Hint> mainHints() const;

    // Recording.
    handheld::ReceptionState receptionState();
    void updateRecording();
    void toggleRecording();
    Panel recordingPanel();
    Panel stationPanel();

    // Controls: profile, remapping, shortcuts and the test screen.
    void loadControls();
    void applyControls(const handheld::ControlConfig& config, bool save = true);
    void resetControls();
    void selectProfile(int direction);
    void startCapture(int function, int shortcut);
    void updateCapture();
    void runShortcuts();
    // SDRPP_HANDHELD_SCRIPT: timed button presses for tests without hands.
    void loadScript();
    void runScript();
    const handheld::ProfileInfo& profileInUse() const;
    std::string buttonLabel(handheld::Function function) const;
    handheld::Button printed(handheld::Button button) const;
    std::vector<handheld::widgets::Hint> boundHints(std::vector<handheld::widgets::Hint> hints) const;
    Panel controlsPanel();
    Panel mappingPanel();
    Panel shortcutsPanel();
    Panel testPanel();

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
    handheld::AudioOutputControls audioOutput;
    handheld::RecordingUI recording;
    std::string detectedProfile;
    // Function or shortcut being captured, -1 if none.
    int captureFunction = -1;
    int captureShortcut = -1;
    double captureUntil = 0.0;
    struct ScriptStep {
        double from = 0.0;
        double until = 0.0;
        handheld::ButtonSet buttons;
        bool quit = false;
    };
    std::vector<ScriptStep> script;
    // Device lists, read when their menu opens (a scan is slow).
    std::vector<std::string> deviceNames;
    std::vector<std::string> audioDeviceNames;
    Screen screen = Screen::Main;
    std::array<int, (size_t)Screen::Count> selections{};
    std::array<Screen, (size_t)Screen::Count> backTargets{};
    bool scrollToSelection = true;
    bool enabled = false;
    // --handheld-only (every port): no desktop frontend; R3 turns the
    // virtual mouse on and off.
    bool handheldOnly = false;
    // The pad has analog sticks (its SDL mapping maps them): their hints and
    // the deadzone setting are shown only then.
    bool hasSticks = false;
    // Select was combined with up/down (zoom), so its release does not mute.
    bool muteChordUsed = false;
    double menuScrollAccumulator = 0.0;
    bool lastMouseMode = false;
    // SDRPP_HANDHELD_SCREEN=mouse: stays on for the screenshot.
    bool keepMouseMode = false;
    // Settings format of the running config (handheldConfigVersion).
    int configVersion = 0;
    // Handheld-only ports: HOLD START shows the spectrum alone, full screen.
    bool spectrumOnly = false;
    bool basicMode = true;
    bool showSpectrum = true;
    bool showWaterfall = true;
    bool showSMeter = true;
    bool autoLevel = true;
    // Band the levels were last fitted for; -2 before the first time.
    int autoLevelBand = -2;
    // When the pending measurement started (ImGui time), negative if none.
    double autoLevelStart = -1.0;
    std::vector<float> autoLevelSamples;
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
    // RDS on FM bands.
    bool fmRds = true;
    double rdsFrequency = 0.0;
    int rdsOverlayApplied = -1;
    std::string fakeRdsName;
    std::string fakeRdsText;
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
    std::vector<float> scanReceiverBins;
    std::vector<float> scanFineBins;
    uint64_t scanReceiverSerial = 0;
    // When the scanner last got a spectrum of the tuning it asked for.
    double scanFrameAt = 0.0;
    handheld::ScanPreset scanPreset = handheld::ScanPreset::CurrentBand;
    // Range used when the tuned frequency is outside every band.
    double scannerStart = 88000000.0;
    double scannerEnd = 108000000.0;
    double scannerStep = 100000.0;
    int scannerMode = 1;
    int scannerSettleMs = 250;
    int scannerLingerMs = 2000;
    float scannerThreshold = 10.0f;
    // The running sweep visits one band at a time and restores the receiver.
    int scanBand = -1;
    std::vector<int> sweepBands;
    // Seek or Scan over several bands: their order, how many were finished, and
    // which of the two it is. Empty for a single range.
    std::vector<int> scanLegs;
    size_t scanLeg = 0;
    handheld::ScanEngine::Task scanLegTask = handheld::ScanEngine::Task::Idle;
    int scanDirection = 1;
    // Reception as it was before a Seek or Scan took it over, for when it ends
    // with nothing.
    struct { int mode = 0; float bandwidth = 0.0f; int deemphasis = 0; bool stereo = false; } scanBefore;
    size_t sweepBand = 0;
    size_t sweepCollected = 0;
    double sweepOrigin = 0.0;
    int sweepDirectSampling = 0;
    bool scanUsingPreset = false;
    struct ScanResult {
        int band = -1;
        int mode = 0;
        float bandwidth = 0.0f;
        float snr = 0.0f;
        int deemphasis = -1;
        bool stereo = false;
        bool hf = false;
        bool saved = false;
        bool ignored = false;
        std::string name;
    };
    std::map<long long, ScanResult> scanResults;
    std::vector<long long> scanResultRows;
    bool scanSortBySignal = false;
    std::optional<long long> scanListening;
    std::optional<long long> scanActionFrequency;
    bool scanMonitoring = false;
    double scanMonitorNext = 0.0;

    struct ScanAdjustment {
        float bandwidth = 0.0f;
        bool stereo = false;
    };
    ScanAdjustment scanOriginal;
    ScanAdjustment scanSuggested;
    double scanAdjustAfter = 0.0;
    double scanAdjustDeadline = 0.0;
    int scanAdjustFrames = 0;
    double scanOccupiedMax = 0.0;
    int scanWeakFrames = 0;
    std::vector<float> scanAdjustBins;
    uint64_t scanAdjustSerial = 0;
    bool scanAdjustMeasuring = false;
    bool scanAdjustPreview = false;
    // The scanner muted the audio; saved, so a kill does not leave it muted.
    bool scanMuted = false;
    // Muting was toggled by hand during the current task.
    bool scanMuteDeclined = false;
    // The saved band is applied once, on the first start of a new install.
    bool bandInitialized = true;

    std::string toast;
    double toastUntil = 0.0;
    handheld::Battery battery;
    double batteryReadAt = 0.0;
    bool batteryLowWarned = false;
    std::string batteryWarning;
    double batteryWarningUntil = 0.0;
};
