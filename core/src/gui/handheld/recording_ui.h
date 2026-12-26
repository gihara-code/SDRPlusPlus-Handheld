#pragma once

#include "radio_controls.h"
#include "source_controls.h"

#include <recording/recorder.h>

#include <dsp/sink/handler_sink.h>
#include <dsp/types.h>

#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

// Connects the recorder to the running receiver: taps the audio before volume
// and mute, describes the reception for the sidecar (radio, signal, hardware,
// station profile), turns changes into events and splits files when the audio
// format changes. All methods run in the UI thread.

namespace handheld {

struct RecordingSettings {
    recording::Format format = recording::Format::WAV;
    int channels = 0; // 0 auto (stereo only for WFM stereo), 1 mono, 2 stereo
    int mp3Bitrate = 128;
    int flacLevel = 0;
    int prerollSeconds = 0;
    std::string directory;
    bool storeSerial = false;
};

// What the UI knows about the reception this frame.
struct ReceptionState {
    std::string stream;
    std::string band;
    std::string memoryName;
    std::string deviceName;
    std::string controllerProfile;
    bool playing = false;
    float snrThreshold = 0.0f;
};

class RecordingUI {
public:
    ~RecordingUI();

    // Loads the settings and the station profile, and repairs recordings left
    // unfinished by a crash (in the background).
    void init(const std::string& root, const RadioControls* radio, const SourceControls* source);
    // Every frame. Returns a message to show, or "".
    std::string update(const ReceptionState& state, double now);
    // Returns a message to show.
    std::string start(const ReceptionState& state);
    void stop();
    bool recording() const { return wanted; }
    // Finishes the file; call before the audio stream goes away.
    void shutdown();

    const RecordingSettings& settings() const { return options; }
    void setSettings(const RecordingSettings& value);
    // Directories offered in the menu, the current one included.
    std::vector<std::string> directories() const;
    static std::vector<recording::Format> formats();

    recording::Status status() const { return recorder.status(); }
    uint64_t freeBytes(double now);
    int sampleRate() const { return rate; }
    int channelCount() const;
    double prerollAvailable() const { return recorder.prerollAvailable(); }

    // Station profile (station.json), edited by hand or from the menu.
    const nlohmann::json& station() const { return profile; }
    void setStationValue(const char* section, const char* key, const nlohmann::json& value);

private:
    void attach(const std::string& stream);
    void detach();
    static void audioHandler(dsp::stereo_t* data, int count, void* ctx);
    bool startFile(const ReceptionState& state);
    nlohmann::json context();
    nlohmann::json locationJson() const;
    void sample(const ReceptionState& state, double now);
    void saveSettings();
    void loadProfile();
    std::string defaultDirectory() const;

    const RadioControls* radio = nullptr;
    const SourceControls* source = nullptr;
    std::string root;
    RecordingSettings options;
    nlohmann::json profile;
    // station.json did not parse: kept aside before anything is written over it.
    bool stationBroken = false;
    // station.json exists but could not be read: never written over.
    bool stationUnreadable = false;
    recording::Recorder recorder;
    std::thread recovery;

    std::unique_ptr<dsp::sink::Handler<dsp::stereo_t>> handler;
    dsp::stream<dsp::stereo_t>* tap = nullptr;
    std::string tapStream;
    int rate = 0;

    // The listener asked to record; files may follow one another meanwhile.
    bool wanted = false;
    bool restart = false;
    std::string sessionId;
    int part = 0;
    int fileChannels = 2;
    unsigned int reported = 0;

    // Reception as last sampled, for events and the sidecar.
    nlohmann::json rf = nlohmann::json::object();
    nlohmann::json rds;
    nlohmann::json hardware;
    nlohmann::json software;
    std::string stationName;
    std::string memoryName;
    double lastSample = 0.0;
    double lastContext = 0.0;
    double lastFrequency = 0.0;
    double reportedFrequency = 0.0;
    double frequencyChangedAt = 0.0;
    int lastMode = -1;
    uint64_t lastCaptured = 0;
    uint64_t sampledCaptured = 0;
    double audioSeenAt = 0.0;
    bool audioMissing = false;
    double weakSince = -1.0;
    bool signalLost = false;
    int signalLosses = 0;
    int interruptions = 0;
    bool wasPlaying = false;

    struct Statistic {
        double min = 0.0, max = 0.0, sum = 0.0;
        uint64_t count = 0;
        void add(double value);
        nlohmann::json json(const char* prefix) const;
    };
    Statistic level, noise, snr;
    float lastLevel = 0.0f;
    float lastSnr = 0.0f;

    double freeReadAt = -10.0;
    uint64_t freeCached = 0;
};

}
