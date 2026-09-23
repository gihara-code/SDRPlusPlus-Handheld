#pragma once

#include <array>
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
    void update(float deltaTime, float deadzone, const VirtualMouseConfig& mouseConfig);
    bool pressed(Action action) const;
    bool repeated(Action action) const;
    bool down(Action action) const;
    bool connected() const { return gamepadConnected; }
    InputMode inputMode() const { return virtualMouse.mode(); }
    bool virtualMouseActive() const { return virtualMouse.active(); }
    void drawVirtualMouse(const VirtualMouseConfig& config) const { virtualMouse.drawCursor(config); }
    void deactivateVirtualMouse() { virtualMouse.deactivate(); }

    float tuneAxis() const { return leftX; }

private:
    struct ButtonState {
        bool down = false;
        bool pressed = false;
        bool repeated = false;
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
    bool confirmSuppressedUntilRelease = false;
    VirtualMouse virtualMouse;
};

}
