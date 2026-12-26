#pragma once

#include <string>

// Receiver hardware, as far as the source knows it; empty when unknown.
struct SourceControlHardware {
    std::string manufacturer;
    std::string product;
    std::string serial;
    std::string tuner;
    bool rtlAgc = false;
    bool offsetTuning = false;
};

struct SourceControlGain {
    bool available = false;
    int index = 0;
    int count = 0;
    float decibels = 0.0f;
};

enum {
    SOURCE_CONTROL_IFACE_GET_AGC,
    SOURCE_CONTROL_IFACE_SET_AGC,
    SOURCE_CONTROL_IFACE_GET_GAIN,
    SOURCE_CONTROL_IFACE_SET_GAIN,
    SOURCE_CONTROL_IFACE_GET_SAMPLE_RATE,
    SOURCE_CONTROL_IFACE_GET_SAMPLE_RATES,
    SOURCE_CONTROL_IFACE_SET_SAMPLE_RATE,
    // RTL-SDR direct sampling (int): 0 off, 1 I branch, 2 Q branch.
    SOURCE_CONTROL_IFACE_GET_DIRECT_SAMPLING,
    SOURCE_CONTROL_IFACE_SET_DIRECT_SAMPLING,
    // Frequency correction in ppm (int).
    SOURCE_CONTROL_IFACE_GET_PPM,
    SOURCE_CONTROL_IFACE_SET_PPM,
    // Bias-T (bool): powers the antenna input.
    SOURCE_CONTROL_IFACE_GET_BIAS_T,
    SOURCE_CONTROL_IFACE_SET_BIAS_T,
    // Connected devices (std::vector<std::string>, rescanned on each call),
    // the selected one (int index, -1 if none) and a new choice (int, only
    // while the source is stopped).
    SOURCE_CONTROL_IFACE_GET_DEVICES,
    SOURCE_CONTROL_IFACE_GET_DEVICE,
    SOURCE_CONTROL_IFACE_SET_DEVICE,
    // SourceControlHardware (out).
    SOURCE_CONTROL_IFACE_GET_HARDWARE,
};
