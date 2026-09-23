#pragma once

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
};
