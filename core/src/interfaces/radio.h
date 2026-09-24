#pragma once

// Stable communication contract shared by the core UI and the radio module.
// Keep command values append-only because modules are loaded dynamically.
enum {
    RADIO_IFACE_CMD_GET_MODE,
    RADIO_IFACE_CMD_SET_MODE,
    RADIO_IFACE_CMD_GET_BANDWIDTH,
    RADIO_IFACE_CMD_SET_BANDWIDTH,
    RADIO_IFACE_CMD_GET_SQUELCH_ENABLED,
    RADIO_IFACE_CMD_SET_SQUELCH_ENABLED,
    RADIO_IFACE_CMD_GET_SQUELCH_LEVEL,
    RADIO_IFACE_CMD_SET_SQUELCH_LEVEL,
    RADIO_IFACE_CMD_GET_TUNING_STEP,
    RADIO_IFACE_CMD_SET_TUNING_STEP,
    // De-emphasis time constant in microseconds: 0 (off), 22, 50 or 75.
    RADIO_IFACE_CMD_GET_DEEMPHASIS,
    RADIO_IFACE_CMD_SET_DEEMPHASIS,
    // WFM stereo decoding (bool). Ignored by the other demodulators.
    RADIO_IFACE_CMD_GET_STEREO,
    RADIO_IFACE_CMD_SET_STEREO,
};

enum {
    RADIO_IFACE_MODE_NFM,
    RADIO_IFACE_MODE_WFM,
    RADIO_IFACE_MODE_AM,
    RADIO_IFACE_MODE_DSB,
    RADIO_IFACE_MODE_USB,
    RADIO_IFACE_MODE_CW,
    RADIO_IFACE_MODE_LSB,
    RADIO_IFACE_MODE_RAW,
    RADIO_IFACE_MODE_COUNT
};
