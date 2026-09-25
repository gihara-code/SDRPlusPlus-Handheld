#pragma once

#include <array>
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
    // For a joystick GLFW has no usable mapping for: SDR++ applies this SDL
    // mapping to its raw axes and buttons instead.
    void setFallbackMapping(int joystick, const GamepadMapping& mapping) {
        fallbackJoystick = joystick;
        fallbackMapping = mapping;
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
    bool leftTriggerDown = false;
    bool rightTriggerDown = false;
    VirtualMouse virtualMouse;
    int fallbackJoystick = -1;
    GamepadMapping fallbackMapping;
};

}
