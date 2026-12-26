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

double SourceControls::nextSampleRate(double from, int direction) const {
    if (!available()) { return from; }
    std::vector<double> rates;
    core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_GET_SAMPLE_RATES, nullptr, &rates);
    if (rates.empty()) { return from; }
    int nearest = 0;
    for (int i = 1; i < (int)rates.size(); ++i) {
        if (std::abs(rates[i] - from) < std::abs(rates[nearest] - from)) { nearest = i; }
    }
    return rates[std::clamp(nearest + direction, 0, (int)rates.size() - 1)];
}

void SourceControls::setSampleRate(double rate) const {
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_SET_SAMPLE_RATE, &rate, nullptr); }
}

int SourceControls::directSampling() const {
    int value = 0;
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_GET_DIRECT_SAMPLING, nullptr, &value); }
    return value;
}

void SourceControls::setDirectSampling(int mode) const {
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_SET_DIRECT_SAMPLING, &mode, nullptr); }
}

int SourceControls::ppm() const {
    int value = 0;
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_GET_PPM, nullptr, &value); }
    return value;
}

void SourceControls::setPpm(int value) const {
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_SET_PPM, &value, nullptr); }
}

bool SourceControls::biasT() const {
    bool value = false;
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_GET_BIAS_T, nullptr, &value); }
    return value;
}

void SourceControls::setBiasT(bool value) const {
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_SET_BIAS_T, &value, nullptr); }
}

std::vector<std::string> SourceControls::devices() const {
    std::vector<std::string> names;
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_GET_DEVICES, nullptr, &names); }
    return names;
}

int SourceControls::device() const {
    int value = -1;
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_GET_DEVICE, nullptr, &value); }
    return value;
}

void SourceControls::setDevice(int index) const {
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_SET_DEVICE, &index, nullptr); }
}

SourceControlHardware SourceControls::hardware() const {
    SourceControlHardware value;
    if (available()) { core::modComManager.callInterface(interfaceName, SOURCE_CONTROL_IFACE_GET_HARDWARE, nullptr, &value); }
    return value;
}

}
