#pragma once
#include <string>
#include <vector>
#include <map>
#include <dsp/stream.h>
#include <dsp/types.h>
#include <utils/event.h>

class SourceManager {
public:
    SourceManager();

    struct SourceHandler {
        dsp::stream<dsp::complex_t>* stream;
        void (*menuHandler)(void* ctx);
        void (*selectHandler)(void* ctx);
        void (*deselectHandler)(void* ctx);
        void (*startHandler)(void* ctx);
        void (*stopHandler)(void* ctx);
        void (*tuneHandler)(double freq, void* ctx);
        void* ctx;
        // Optional: why the source is not delivering (a failed start, or a read
        // that ended by itself); nullptr when all is well.
        const char* (*errorHandler)(void* ctx) = nullptr;
        // Optional: a problem that did not stop the source, returned once.
        const char* (*warningHandler)(void* ctx) = nullptr;
    };

    using CaptureTuneHandler = void (*)(double frequency, int capture, void* ctx);

    struct CaptureTuning {
        int id = 0;
        double centerHz = 0.0;
    };

    enum TuningMode {
        NORMAL,
        PANADAPTER
    };

    void registerSource(std::string name, SourceHandler* handler);
    void registerSource(std::string name, SourceHandler* handler, CaptureTuneHandler captureTune);
    void unregisterSource(std::string name);
    void selectSource(std::string name);
    void showSelectedMenu();
    void start();
    void stop();
    // The selected source's complaint, nullptr if none (or it does not report).
    const char* error();
    const char* takeWarning();
    void tune(double freq);
    void setTuningOffset(double offset);
    void setTuningMode(TuningMode mode);
    void setPanadpterIF(double freq);
    bool hasCaptureTuning() const { return selectedCaptureTune != nullptr; }
    CaptureTuning captureTuning() const { return capture; }

    std::vector<std::string> getSourceNames();
    std::string getSelectedSourceName();

    Event<std::string> onSourceRegistered;
    Event<std::string> onSourceUnregister;
    Event<std::string> onSourceUnregistered;
    Event<double> onRetune;

private:
    double deviceFrequency(double centerHz) const;
    void tuneCapture(double centerHz);

    std::map<std::string, SourceHandler*> sources;
    std::string selectedName;
    SourceHandler* selectedHandler = NULL;
    double tuneOffset;
    double currentFreq = 0.0;
    double ifFreq = 0.0;
    TuningMode tuneMode = TuningMode::NORMAL;
    dsp::stream<dsp::complex_t> nullSource;
    std::map<std::string, CaptureTuneHandler> captureTuners;
    CaptureTuneHandler selectedCaptureTune = nullptr;
    CaptureTuning capture;
    int lastCaptureId = 0;
    double captureDeviceHz = 0.0;
};
