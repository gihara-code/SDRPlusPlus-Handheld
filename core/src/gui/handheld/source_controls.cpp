#include "source_controls.h"

#include <core.h>
#include <interfaces/source_control.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace handheld {

void SourceControls::refresh() {
    if (!interfaceName.empty() && core::modComManager.interfaceExists(interfaceName)) { return; }
    interfaceName.clear();
    auto names = core::modComManager.getInterfacesForModule("rtl_sdr_source");
    if (!names.empty()) { interfaceName = names.front(); }
}

bool SourceControls::agc() const {
    bool value = false;
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_GET_AGC, nullptr, &value); }
    return value;
}

void SourceControls::setAgc(bool value) const {
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_SET_AGC, &value, nullptr); }
}

bool SourceControls::gainAvailable() const {
    SourceControlGain gain;
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_GET_GAIN, nullptr, &gain); }
    return gain.available;
}

float SourceControls::gainDb() const {
    SourceControlGain gain;
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_GET_GAIN, nullptr, &gain); }
    return gain.decibels;
}

void SourceControls::changeGain(int direction) const {
    SourceControlGain gain;
    if (!available()) { return; }
    core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_GET_GAIN, nullptr, &gain);
    if (!gain.available) { return; }
    int next = gain.index + direction;
    core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_SET_GAIN, &next, nullptr);
}

double SourceControls::sampleRate() const {
    double value = 0.0;
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_GET_SAMPLE_RATE, nullptr, &value); }
    return value;
}

void SourceControls::changeSampleRate(int direction) const {
    if (!available() || !direction) { return; }
    std::vector<double> rates;
    core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_GET_SAMPLE_RATES, nullptr, &rates);
    if (rates.empty()) { return; }
    double current = sampleRate();
    int nearest = 0;
    for (int i = 1; i < (int)rates.size(); ++i) {
        if (std::abs(rates[i] - current) < std::abs(rates[nearest] - current)) { nearest = i; }
    }
    nearest = std::clamp(nearest + direction, 0, (int)rates.size() - 1);
    double next = rates[nearest];
    core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_SET_SAMPLE_RATE, &next, nullptr);
}

int SourceControls::directSampling() const {
    int value = 0;
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_GET_DIRECT_SAMPLING, nullptr, &value); }
    return value;
}

void SourceControls::setDirectSampling(int mode) const {
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_SET_DIRECT_SAMPLING, &mode, nullptr); }
}

}
