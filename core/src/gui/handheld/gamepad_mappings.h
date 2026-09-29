#pragma once

#include <array>
#include <string>

// SDL gamepad mappings (gamecontrollerdb.txt, as PortMaster provides them)
// adapted for GLFW, which reads the pad natively but ignores SDL's files and
// environment variables. Pure text handling, unit tested in
// ports/x55/test_gamepad_mappings.cpp.

namespace handheld {

// SDL 2.26 and later store a CRC of the device name in bytes 2-3 of the
// GUID, where GLFW 3.3 always has zero. Clearing them lets GLFW match the
// same device. Comments, blank lines and malformed lines are dropped.
std::string normalizeMappingGuids(const std::string& mappings);

// The mapping for a joystick called `name`, rewritten to carry `guid`, or ""
// when no Linux mapping has that name. Used when the GUIDs still differ
// (other driver versions). The last match wins: PortMaster appends the
// mapping generated from EmulationStation's input configuration.
std::string mappingForName(const std::string& mappings, const std::string& name, const std::string& guid);

// The Linux mapping line for a joystick: the last one whose GUID matches
// after normalization, else the last one with the same name; "" if none.
std::string findMapping(const std::string& mappings, const std::string& name, const std::string& guid);

// An SDL mapping applied by SDR++ itself. GLFW 3.3 rejects any mapping that
// uses SDL's output modifiers ("+leftx:b5"), which PortMaster generates for
// some pads, without an error.
struct GamepadMapping {
    struct Input {
        char type = 0;    // 'a' axis, 'b' button, 'h' hat, 0 unmapped
        int index = 0;
        int hatMask = 0;  // SDL/GLFW hat bits: 1 up, 2 right, 4 down, 8 left
        int half = 0;     // +1 / -1: only that half of the axis ("+a2")
        bool invert = false;
    };
    struct Axis {
        Input full;
        Input positive;   // "+leftx:..."
        Input negative;   // "-leftx:..."
    };
    // In GLFW's gamepad order: buttons A, B, X, Y, LB, RB, Back, Start,
    // Guide, L3, R3, D-pad up, right, down, left; axes left X/Y, right X/Y,
    // left and right trigger.
    std::array<Input, 15> buttons;
    std::array<Axis, 6> axes;

    // A stick maps to a full axis ("leftx:a0"); pads without sticks leave
    // them out or put the D-pad there.
    bool hasSticks() const {
        for (int i = 0; i < 4; ++i) {
            if (axes[i].full.type == 'a' && !axes[i].full.half) { return true; }
        }
        return false;
    }
};

// False for other platforms and lines without any usable element.
bool parseMapping(const std::string& line, GamepadMapping& mapping);

struct GamepadState {
    std::array<unsigned char, 15> buttons{}; // 1 pressed
    std::array<float, 6> axes{};             // -1..1; triggers -1 released
};

// Raw joystick values as GLFW reports them (axes -1..1, buttons 0/1, hat
// bits) turned into gamepad values the way GLFW does for its own mappings.
GamepadState applyMapping(const GamepadMapping& mapping, const float* axes, int axisCount,
    const unsigned char* buttons, int buttonCount, const unsigned char* hats, int hatCount);

}
