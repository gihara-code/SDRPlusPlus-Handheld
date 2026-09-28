#pragma once

#include <string>
#include <vector>

namespace handheld {

// Reads a gamepad straight from /dev/input/event*, for devices GLFW does not
// list (the R35S's r33s_joypad under Westonpack). Buttons, axes and hats are
// numbered like SDL's Linux backend, so PortMaster's SDL mapping applies.
// It uses raw system calls: an LD_PRELOAD wrapper (Crusty) may hide input
// devices from libc's open().
class EvdevGamepad {
public:
    struct DeviceInfo {
        std::string path;
        std::string name;
        std::string guid;  // SDL format, CRC field zero
        int openError = 0; // errno of the raw open, 0 if it opened
        int libcError = 0; // errno of libc's open(), 0 if it opened
        bool grabbed = false; // another process holds it exclusively (EVIOCGRAB)
        int buttons = 0;
        int axes = 0;
        int hats = 0;
    };

    EvdevGamepad() = default;
    EvdevGamepad(const EvdevGamepad&) = delete;
    EvdevGamepad& operator=(const EvdevGamepad&) = delete;
    ~EvdevGamepad() { close(); }

    // /dev/input/event0 .. event31 that exist.
    static std::vector<DeviceInfo> scan();
    static std::string sdlGuid(int bus, int vendor, int product, int version);

    bool open(const std::string& path);
    void close();
    bool isOpen() const { return fd >= 0; }
    // Reads pending events; false once the device is gone.
    bool poll();

    // Axes -1..1, buttons 0/1, hats as SDL/GLFW bits (1 up, 2 right, 4 down, 8 left).
    const std::vector<float>& axes() const { return axisValues; }
    const std::vector<unsigned char>& buttons() const { return buttonValues; }
    const std::vector<unsigned char>& hats() const { return hatValues; }

private:
    struct AxisRange {
        int min = -32768;
        int max = 32767;
    };

    void setAxis(int index, int value);

    int fd = -1;
    std::vector<int> keyMap;  // key code -> button, -1 if none
    std::vector<int> absMap;  // abs code -> axis, -1 if none (hats excluded)
    std::vector<int> hatMap;  // hat pair (0-3) -> hat, -1 if none
    std::vector<AxisRange> ranges;
    std::vector<float> axisValues;
    std::vector<unsigned char> buttonValues;
    std::vector<unsigned char> hatValues;
    std::vector<int> hatX;
    std::vector<int> hatY;
};

}
