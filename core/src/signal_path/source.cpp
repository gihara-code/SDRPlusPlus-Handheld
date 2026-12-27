#include <server.h>
#include <signal_path/source.h>
#include <utils/flog.h>
#include <signal_path/signal_path.h>
#include <core.h>
#include <limits>

SourceManager::SourceManager() {
}

void SourceManager::registerSource(std::string name, SourceHandler* handler) {
    registerSource(name, handler, nullptr);
}

void SourceManager::registerSource(std::string name, SourceHandler* handler, CaptureTuneHandler captureTune) {
    if (sources.find(name) != sources.end()) {
        flog::error("Tried to register new source with existing name: {0}", name);
        return;
    }
    sources[name] = handler;
    if (captureTune) { captureTuners[name] = captureTune; }
    onSourceRegistered.emit(name);
}

void SourceManager::unregisterSource(std::string name) {
    if (sources.find(name) == sources.end()) {
        flog::error("Tried to unregister non existent source: {0}", name);
        return;
    }
    onSourceUnregister.emit(name);
    if (name == selectedName) {
        if (selectedHandler != NULL) {
            sources[selectedName]->deselectHandler(sources[selectedName]->ctx);
        }
        sigpath::iqFrontEnd.setInput(&nullSource);
        selectedHandler = NULL;
        selectedCaptureTune = nullptr;
        capture = {};
    }
    sources.erase(name);
    captureTuners.erase(name);
    onSourceUnregistered.emit(name);
}

std::vector<std::string> SourceManager::getSourceNames() {
    std::vector<std::string> names;
    for (auto const& [name, src] : sources) { names.push_back(name); }
    return names;
}

std::string SourceManager::getSelectedSourceName() {
    return selectedName;
}

void SourceManager::selectSource(std::string name) {
    if (sources.find(name) == sources.end()) {
        flog::error("Tried to select non existent source: {0}", name);
        return;
    }
    if (selectedHandler != NULL) {
        sources[selectedName]->deselectHandler(sources[selectedName]->ctx);
    }
    selectedHandler = sources[name];
    auto tune = captureTuners.find(name);
    selectedCaptureTune = tune == captureTuners.end() ? nullptr : tune->second;
    capture = {};
    selectedHandler->selectHandler(selectedHandler->ctx);
    selectedName = name;
    if (core::args["server"].b()) {
        server::setInput(selectedHandler->stream);
    }
    else {
        sigpath::iqFrontEnd.setInput(selectedHandler->stream);
    }
    // Set server input here
}

void SourceManager::showSelectedMenu() {
    if (selectedHandler == NULL) {
        return;
    }
    selectedHandler->menuHandler(selectedHandler->ctx);
}

void SourceManager::start() {
    if (selectedHandler == NULL) {
        return;
    }
    if (selectedCaptureTune && currentFreq > 0.0) {
        capture = {};
        tuneCapture(currentFreq);
    }
    selectedHandler->startHandler(selectedHandler->ctx);
}

void SourceManager::stop() {
    if (selectedHandler == NULL) {
        return;
    }
    selectedHandler->stopHandler(selectedHandler->ctx);
    capture = {};
}

const char* SourceManager::error() {
    if (selectedHandler == NULL || !selectedHandler->errorHandler) { return nullptr; }
    return selectedHandler->errorHandler(selectedHandler->ctx);
}

void SourceManager::tune(double freq) {
    if (selectedHandler == NULL) {
        return;
    }
    if (selectedCaptureTune) { tuneCapture(freq); }
    else { selectedHandler->tuneHandler(deviceFrequency(freq), selectedHandler->ctx); }
    onRetune.emit(freq);
    currentFreq = freq;
}

double SourceManager::deviceFrequency(double centerHz) const {
    return (tuneMode == TuningMode::NORMAL ? centerHz : ifFreq) + tuneOffset;
}

const char* SourceManager::takeWarning() {
    if (selectedHandler == NULL || !selectedHandler->warningHandler) { return nullptr; }
    return selectedHandler->warningHandler(selectedHandler->ctx);
}

void SourceManager::tuneCapture(double centerHz) {
    double deviceHz = deviceFrequency(centerHz);
    if (capture.id && capture.centerHz == centerHz && captureDeviceHz == deviceHz) { return; }
    lastCaptureId = lastCaptureId == std::numeric_limits<int>::max() ? 1 : lastCaptureId + 1;
    capture = { lastCaptureId, centerHz };
    captureDeviceHz = deviceHz;
    selectedCaptureTune(deviceHz, capture.id, selectedHandler->ctx);
}

void SourceManager::setTuningOffset(double offset) {
    tuneOffset = offset;
    tune(currentFreq);
}

void SourceManager::setTuningMode(TuningMode mode) {
    tuneMode = mode;
    tune(currentFreq);
}

void SourceManager::setPanadpterIF(double freq) {
    ifFreq = freq;
    tune(currentFreq);
}
