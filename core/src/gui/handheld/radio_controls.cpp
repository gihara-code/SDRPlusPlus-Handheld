#include "radio_controls.h"

#include <core.h>
#include <interfaces/radio.h>

namespace handheld {

bool RadioControls::available() const {
    return !interfaceName.empty() && core::modComManager.interfaceExists(interfaceName) &&
        core::modComManager.getModuleName(interfaceName) == "radio";
}

int RadioControls::mode() const {
    int value = RADIO_IFACE_MODE_WFM;
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_GET_MODE, nullptr, &value); }
    return value;
}

void RadioControls::setMode(int value) const {
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_SET_MODE, &value, nullptr); }
}

std::string RadioControls::modeName() const {
    static const char* names[] = { "NFM", "WFM", "AM", "DSB", "USB", "CW", "LSB", "RAW" };
    int value = mode();
    return (value >= 0 && value < RADIO_IFACE_MODE_COUNT) ? names[value] : "---";
}

float RadioControls::bandwidth() const {
    float value = 0.0f;
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_GET_BANDWIDTH, nullptr, &value); }
    return value;
}

void RadioControls::setBandwidth(float value) const {
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_SET_BANDWIDTH, &value, nullptr); }
}

std::vector<float> RadioControls::bandwidthPresets() const {
    switch (mode()) {
        case RADIO_IFACE_MODE_WFM: return { 80000, 120000, 150000, 180000, 200000 };
        case RADIO_IFACE_MODE_NFM: return { 5000, 6250, 10000, 12500, 25000, 50000 };
        case RADIO_IFACE_MODE_AM:
        case RADIO_IFACE_MODE_DSB: return { 3000, 5000, 6000, 9000, 12000 };
        case RADIO_IFACE_MODE_CW: return { 300, 500, 800, 1200, 2400 };
        case RADIO_IFACE_MODE_USB:
        case RADIO_IFACE_MODE_LSB: return { 1200, 1800, 2400, 3000, 5000 };
        default: return { bandwidth() };
    }
}

int RadioControls::tuningStep() const {
    int value = 100000;
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_GET_TUNING_STEP, nullptr, &value); }
    return value;
}

void RadioControls::setTuningStep(int value) const {
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_SET_TUNING_STEP, &value, nullptr); }
}

bool RadioControls::squelchEnabled() const {
    bool value = false;
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_GET_SQUELCH_ENABLED, nullptr, &value); }
    return value;
}

void RadioControls::setSquelchEnabled(bool value) const {
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_SET_SQUELCH_ENABLED, &value, nullptr); }
}

float RadioControls::squelchLevel() const {
    float value = -100.0f;
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_GET_SQUELCH_LEVEL, nullptr, &value); }
    return value;
}

void RadioControls::setSquelchLevel(float value) const {
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_SET_SQUELCH_LEVEL, &value, nullptr); }
}

int RadioControls::deemphasis() const {
    int value = 0;
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_GET_DEEMPHASIS, nullptr, &value); }
    return value;
}

void RadioControls::setDeemphasis(int value) const {
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_SET_DEEMPHASIS, &value, nullptr); }
}

bool RadioControls::stereo() const {
    bool value = false;
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_GET_STEREO, nullptr, &value); }
    return value;
}

void RadioControls::setStereo(bool value) const {
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_SET_STEREO, &value, nullptr); }
}

bool RadioControls::rds() const {
    bool value = false;
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_GET_RDS, nullptr, &value); }
    return value;
}

void RadioControls::setRds(bool value) const {
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_SET_RDS, &value, nullptr); }
}

RadioRdsInfo RadioControls::rdsInfo() const {
    RadioRdsInfo info;
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_GET_RDS_INFO, nullptr, &info); }
    return info;
}

void RadioControls::resetRds() const {
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_RESET_RDS, nullptr, nullptr); }
}

void RadioControls::setRdsOverlay(bool value) const {
    if (available()) { core::modComManager.callInterface(interfaceName, RADIO_IFACE_CMD_SET_RDS_OVERLAY, &value, nullptr); }
}

}
