#pragma once

#include <array>
#include <string>
#include "evdev_gamepad.h"
#include "gamepad_mappings.h"
#include "virtual_mouse.h"

namespace handheld {

enum class Action {
    Up,
    Down,
    Left,
    Right,
    Confirm,
    Back,
    Alt,
    Favorite,
    Menu,
    Mute,
    StepDown,
    StepUp,
    VolumeDown,
    VolumeUp,
    // Handheld-only ports: R1 / R2 (the X55 uses them as mouse buttons).
    SeekUp,
    SeekDown,
    Count
};

class ControllerInput {
public:
    // focusNavigation is true while the handheld frontend owns logical focus.
    // In the desktop frontend the D-pad does not hide the virtual cursor.
    void update(float deltaTime, float deadzone, const VirtualMouseConfig& mouseConfig, bool focusNavigation = true);
    bool pressed(Action action) const;
    bool repeated(Action action) const;
    bool down(Action action) const;
    // Released before the long-press threshold (a short tap).
    bool tapped(Action action) const;
    // Fires once when the button has been held for LONG_PRESS_SECONDS.
    bool longPressed(Action action) const;
    bool connected() const { return gamepadConnected; }
    InputMode inputMode() const { return virtualMouse.mode(); }
    bool virtualMouseActive() const { return virtualMouse.active(); }
    void drawVirtualMouse(const VirtualMouseConfig& config) const { virtualMouse.drawCursor(config); }
    void deactivateVirtualMouse() { virtualMouse.deactivate(); }

    float tuneAxis() const { return leftX; }
    // Handheld-only ports: right stick X fine-tunes, Y zooms the spectrum.
    // Always 0 while the right stick drives the virtual mouse.
    float fineTuneAxis() const { return handheldOnly ? rightXFiltered : 0.0f; }
    float zoomAxis() const { return handheldOnly ? rightYFiltered : 0.0f; }
    // Without the desktop frontend there is nothing to point at: R1/R2 and
    // the right stick become receiver controls and the virtual mouse is off.
    void setHandheldOnly(bool value) { handheldOnly = value; }
    // For a joystick GLFW has no usable mapping for: SDR++ applies this SDL
    // mapping to its raw axes and buttons instead.
    void setFallbackMapping(int joystick, const GamepadMapping& mapping) {
        fallbackJoystick = joystick;
        fallbackMapping = mapping;
    }
    // For a pad GLFW does not list at all: read /dev/input/eventN directly
    // and apply this SDL mapping. False if the device cannot be opened.
    bool setEvdevGamepad(const std::string& path, const GamepadMapping& mapping) {
        evdevMapping = mapping;
        return evdev.open(path);
    }

    static constexpr float LONG_PRESS_SECONDS = 1.0f;

private:
    struct ButtonState {
        bool down = false;
        bool pressed = false;
        bool repeated = false;
        bool released = false;
        bool longPressed = false;
        bool longFired = false;
        float heldFor = 0.0f;
        float nextRepeat = 0.32f;
    };

    void set(Action action, bool isDown, float deltaTime);

    std::array<ButtonState, static_cast<size_t>(Action::Count)> buttons{};
    bool gamepadConnected = false;
    float leftX = 0.0f;
    float leftY = 0.0f;
    float rightX = 0.0f;
    float rightY = 0.0f;
    float rightXFiltered = 0.0f;
    float rightYFiltered = 0.0f;
    bool handheldOnly = false;
    bool leftTriggerDown = false;
    bool rightTriggerDown = false;
    VirtualMouse virtualMouse;
    int fallbackJoystick = -1;
    GamepadMapping fallbackMapping;
    EvdevGamepad evdev;
    GamepadMapping evdevMapping;
};

}
