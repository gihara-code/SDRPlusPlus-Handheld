#include "handheld_ui.h"

#include "bands.h"
#include <algorithm>
#include <cmath>
#include <core.h>
#include <gui/gui.h>
#include <signal_path/signal_path.h>

namespace {

constexpr const char* FREQUENCY_MANAGER = "Frequency Manager";

const char* modeLabel(int mode) {
    static const char* names[] = { "NFM", "WFM", "AM", "DSB", "USB", "CW", "LSB", "RAW" };
    return mode >= 0 && mode < RADIO_IFACE_MODE_COUNT ? names[mode] : "---";
}

}

void HandheldUI::listenToScanResult(long long frequency, bool monitoring) {
    auto it = scanResults.find(frequency);
    if (it == scanResults.end() || it->second.ignored) { return; }
    if (!gui::mainWindow.isPlaying() || !radio.available()) {
        showToast("START THE RECEIVER FIRST");
        return;
    }
    if (!monitoring) { stopScanner(false); }
    const ScanResult& result = it->second;
    if (sourceControls.available()) {
        int direct = result.hf && hfDirectSampling ? 2 : 0;
        if (direct != sourceControls.directSampling()) { sourceControls.setDirectSampling(direct); }
    }
    if (radio.mode() != result.mode) { radio.setMode(result.mode); }
    if (radio.bandwidth() != result.bandwidth) { radio.setBandwidth(result.bandwidth); }
    if (result.deemphasis >= 0 && radio.deemphasis() != result.deemphasis) { radio.setDeemphasis(result.deemphasis); }
    if (result.mode == RADIO_IFACE_MODE_WFM) {
        if (radio.stereo() != result.stereo) { radio.setStereo(result.stereo); }
        if (radio.rds() != fmRds) { radio.setRds(fmRds); }
    }
    gui::mainWindow.tuneTo(frequency);
    scanListening = frequency;
}

void HandheldUI::saveScanResult(long long frequency) {
    auto it = scanResults.find(frequency);
    if (it == scanResults.end() || it->second.ignored) { return; }
    if (!core::modComManager.interfaceExists(FREQUENCY_MANAGER)) {
        showToast("FREQUENCY MANAGER NOT AVAILABLE");
        return;
    }
    ScanResult& result = it->second;
    if (scanListening == frequency && radio.available() && std::llround(gui::mainWindow.getTunedFrequency()) == frequency) {
        result.mode = radio.mode();
        result.bandwidth = radio.bandwidth();
    }
    FrequencyManagerBookmark bookmark;
    bookmark.listName = "Scanner";
    bookmark.name = memoryName(result.band >= 0 ? handheld::bands()[result.band].shortName : "Scan", frequency);
    bookmark.frequency = frequency;
    bookmark.mode = result.mode;
    bookmark.bandwidth = result.bandwidth;
    if (!core::modComManager.callInterface(FREQUENCY_MANAGER, FREQUENCY_MANAGER_IFACE_ADD_BOOKMARK, &bookmark, nullptr)) {
        showToast("COULD NOT SAVE RESULT");
        return;
    }
    result.saved = true;
    refreshBookmarks();
    showToast("SAVED " + handheld::widgets::formatFrequency(frequency));
}

void HandheldUI::startScanMonitoring() {
    if (!gui::mainWindow.isPlaying() || !radio.available()) {
        showToast("START THE RECEIVER FIRST");
        return;
    }
    stopScanner(false);
    scanMonitoring = true;
    scanMonitorNext = ImGui::GetTime();
    showToast("MONITORING TEMPORARY RESULTS");
}

void HandheldUI::updateScanMonitoring() {
    double now = ImGui::GetTime();
    if (now < scanMonitorNext) { return; }
    auto first = scanListening ? scanResults.upper_bound(*scanListening) : scanResults.begin();
    auto visible = [](const auto& entry) { return !entry.second.ignored; };
    auto next = std::find_if(first, scanResults.end(), visible);
    if (next == scanResults.end()) { next = std::find_if(scanResults.begin(), scanResults.end(), visible); }
    if (next == scanResults.end()) {
        stopScanner(false);
        showToast("NO RESULTS TO MONITOR");
        return;
    }
    if (scanListening != next->first || std::llround(gui::mainWindow.getTunedFrequency()) != next->first) {
        listenToScanResult(next->first, true);
    }
    scanMonitorNext = now + std::max(0.5, (scannerSettleMs + scannerLingerMs) / 1000.0);
}

void HandheldUI::startScanAdjustment(long long frequency) {
    if (!gui::mainWindow.isPlaying() || !radio.available()) {
        showToast("START THE RECEIVER FIRST");
        return;
    }
    if (!sigpath::sourceManager.hasCaptureTuning()) {
        showToast("THIS SOURCE DOES NOT REPORT SCAN TUNING");
        return;
    }
    stopScanner(false);
    if (scanListening != frequency || std::llround(gui::mainWindow.getTunedFrequency()) != frequency) { listenToScanResult(frequency); }
    if (scanListening != frequency || std::llround(gui::mainWindow.getTunedFrequency()) != frequency) { return; }
    scanOriginal = { radio.bandwidth(), radio.stereo() };
    scanSuggested = scanOriginal;
    scanAdjustAfter = ImGui::GetTime() + scannerSettleMs / 1000.0;
    scanAdjustDeadline = scanAdjustAfter + 2.0;
    scanAdjustFrames = 0;
    scanOccupiedMax = 0.0;
    scanWeakFrames = 0;
    scanAdjustMeasuring = true;
    scanAdjustPreview = false;
    openScreen(Screen::ScanAdjust);
}

void HandheldUI::updateScanAdjustment() {
    if (!scanAdjustMeasuring || screen != Screen::ScanAdjust || !scanListening) { return; }
    double now = ImGui::GetTime();
    if (now >= scanAdjustDeadline || !gui::mainWindow.isPlaying() || !radio.available() ||
        std::llround(gui::mainWindow.getTunedFrequency()) != *scanListening) {
        scanAdjustMeasuring = false;
        return;
    }
    if (now < scanAdjustAfter) { return; }
    double span = 0.0;
    double start = 0.0;
    double radius = 2.0 * scanOriginal.bandwidth;
    const auto tuning = sigpath::sourceManager.captureTuning();
    if (!gui::waterfall.copyScanBins(tuning.id, tuning.centerHz, *scanListening - radius, *scanListening + radius,
            scanAdjustBins, start, span, scanAdjustSerial)) { return; }
    handheld::Spectrum spectrum{ scanAdjustBins.data(), (int)scanAdjustBins.size(), start, span, tuning.centerHz };
    double occupied = handheld::occupiedScanBandwidth(spectrum, *scanListening, scanOriginal.bandwidth);
    if (occupied > 0.0) {
        scanOccupiedMax = std::max(scanOccupiedMax, occupied);
        ++scanAdjustFrames;
        float floor = handheld::noiseFloor(spectrum, start, start + span);
        if (handheld::channelLevel(spectrum, *scanListening, scanOriginal.bandwidth) - floor < 18.0f) { ++scanWeakFrames; }
    }
    if (scanAdjustFrames < 3) { return; }

    // Cap how far the filter can narrow from a short observation. FM in
    // particular needs room for modulation peaks that may not have arrived yet.
    double minimum = std::max(scanOccupiedMax, scanOriginal.bandwidth * 0.7);
    if (radio.mode() == RADIO_IFACE_MODE_WFM) {
        minimum = std::max(minimum, 120000.0);
        if (scanWeakFrames >= 2) { scanSuggested.stereo = false; }
    }
    for (float candidate : radio.bandwidthPresets()) {
        if (candidate >= minimum && candidate < scanOriginal.bandwidth) {
            scanSuggested.bandwidth = candidate;
            break;
        }
    }
    scanAdjustMeasuring = false;
}

void HandheldUI::restoreScanAdjustment() {
    scanAdjustMeasuring = false;
    if (scanAdjustPreview && radio.available()) {
        radio.setBandwidth(scanOriginal.bandwidth);
        radio.setStereo(scanOriginal.stereo);
    }
    scanAdjustPreview = false;
}

HandheldUI::Panel HandheldUI::scanResultsPanel() {
    Panel panel;
    panel.title = "TEMPORARY RESULTS";
    std::optional<long long> selected;
    int row = selection() - 1;
    if (row >= 0 && row < (int)scanResultRows.size()) { selected = scanResultRows[row]; }
    scanResultRows.clear();
    for (auto& [frequency, result] : scanResults) {
        if (!result.ignored) { scanResultRows.push_back(frequency); }
    }
    if (scanResultRows.empty()) {
        panel.emptyText = "Run a sweep to find stations.";
        panel.hints = { { "B", "BACK" }, { "START", "CLOSE" } };
        return panel;
    }
    if (scanListening && scanResults.count(*scanListening) && radio.available() && radio.rds() &&
        std::llround(gui::mainWindow.getTunedFrequency()) == *scanListening && rdsFrequency == *scanListening) {
        std::string name = rdsInfo().name;
        if (!name.empty()) { scanResults.at(*scanListening).name = std::move(name); }
    }
    if (scanSortBySignal) {
        std::stable_sort(scanResultRows.begin(), scanResultRows.end(), [&](long long a, long long b) {
            return scanResults.at(a).snr > scanResults.at(b).snr;
        });
    }
    if (selected) {
        auto it = std::find(scanResultRows.begin(), scanResultRows.end(), *selected);
        if (it != scanResultRows.end()) { selection() = (int)(it - scanResultRows.begin()) + 1; }
    }
    panel.items.push_back({ "Order", scanSortBySignal ? "SIGNAL" : "FREQUENCY",
        [this](int) { scanSortBySignal = !scanSortBySignal; }, {} });
    for (long long frequency : scanResultRows) {
        const ScanResult& result = scanResults.at(frequency);
        std::string label = handheld::widgets::formatFrequency(frequency);
        if (!result.name.empty()) { label += " " + result.name; }
        std::string value = modeLabel(result.mode);
        value += " +" + std::to_string(std::lround(result.snr)) + " dB";
        if (result.saved) { value += " *"; }
        if (scanListening == frequency && std::llround(gui::mainWindow.getTunedFrequency()) == frequency) { label = "> " + label; }
        panel.items.push_back({ label, value, {}, [this, frequency]() { listenToScanResult(frequency); } });
    }
    if (scanMonitoring) {
        panel.items.push_back({ "Stop monitoring", "", {}, [this]() { stopScanner(); } });
    }
    panel.hints = { { "A", "LISTEN" }, { "X", "SAVE" }, { "Y", "ACTIONS" }, { "B", "BACK" } };
    return panel;
}

HandheldUI::Panel HandheldUI::scanResultActionsPanel() {
    Panel panel;
    panel.title = scanActionFrequency ? handheld::widgets::formatFrequency(*scanActionFrequency) : "RESULT";
    if (!scanActionFrequency) { return panel; }
    long long frequency = *scanActionFrequency;
    panel.items = {
        { "Adjust reception", "", {}, [this, frequency]() { startScanAdjustment(frequency); }, true },
        { "Save result", "", {}, [this, frequency]() { saveScanResult(frequency); } },
        { "Ignore signal", "", {}, [this, frequency]() {
            auto it = scanResults.find(frequency);
            if (it != scanResults.end()) { it->second.ignored = true; }
            goBack();
        } },
        { scanMonitoring ? "Stop monitoring" : "Monitor results", "", {}, [this]() {
            if (scanMonitoring) { stopScanner(); }
            else { startScanMonitoring(); }
            goBack();
        } },
    };
    panel.hints = handheld::widgets::panelHints(false);
    return panel;
}

HandheldUI::Panel HandheldUI::scanAdjustPanel() {
    using handheld::widgets::formatBandwidth;
    Panel panel;
    panel.title = "ADJUST RECEPTION";
    auto describe = [&](const ScanAdjustment& value) {
        std::string text = formatBandwidth(value.bandwidth);
        if (radio.mode() == RADIO_IFACE_MODE_WFM) { text += value.stereo ? " STEREO" : " MONO"; }
        return text;
    };
    panel.items.push_back({ "Current", describe(scanOriginal), {}, {} });
    bool changed = scanSuggested.bandwidth != scanOriginal.bandwidth || scanSuggested.stereo != scanOriginal.stereo;
    panel.items.push_back({ "Suggestion", scanAdjustMeasuring ? "MEASURING" :
        (changed ? describe(scanSuggested) : "KEEP CURRENT"), {}, {} });
    if (changed) {
        auto apply = [this]() {
            if (!radio.available()) { return; }
            radio.setBandwidth(scanSuggested.bandwidth);
            radio.setStereo(scanSuggested.stereo);
            scanAdjustPreview = true;
        };
        panel.items.push_back({ scanAdjustPreview ? "Playing suggestion" : "Listen to suggestion", "", {}, apply });
        panel.items.push_back({ "Apply adjustment", "", {}, [this, apply]() {
            apply();
            auto it = scanListening ? scanResults.find(*scanListening) : scanResults.end();
            if (it != scanResults.end() && radio.available()) {
                if (it->second.bandwidth != radio.bandwidth() || it->second.stereo != radio.stereo()) { it->second.saved = false; }
                it->second.bandwidth = radio.bandwidth();
                it->second.stereo = radio.stereo();
            }
            scanAdjustPreview = false;
            goBack();
        } });
        if (scanAdjustPreview) { panel.items.push_back({ "Undo preview", "", {}, [this]() { restoreScanAdjustment(); } }); }
    }
    panel.hints = handheld::widgets::panelHints(false);
    return panel;
}
