#pragma once

// Output device choice of the audio sink module, for frontends without its
// menu. Keep command values append-only because modules are loaded
// dynamically.
enum {
    // Device names (std::vector<std::string>).
    AUDIO_OUTPUT_IFACE_GET_DEVICES,
    // Index of the device in use (int), -1 if none.
    AUDIO_OUTPUT_IFACE_GET_DEVICE,
    // Switch to a device (int index); playback restarts on it.
    AUDIO_OUTPUT_IFACE_SET_DEVICE,
};
