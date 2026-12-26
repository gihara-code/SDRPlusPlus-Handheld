#pragma once

#include <array>
#include <string>
#include "evdev_gamepad.h"
#include "gamepad_mappings.h"
#include "input_mapping.h"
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
    // Handheld-only: R1 / R2 (mouse buttons in the desktop-capable build).
    SeekUp,
    SeekDown,
    // Handheld-only: L1 / L2 (volume in the desktop-capable build).
    MemoryPrevious,
    MemoryNext,
    // Handheld-only: R3 turns the virtual mouse on and off.
    MouseToggle,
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
    // Button profile, swaps, bindings and shortcuts. Physical controls only
    // reach the rest of the program through them.
    void setTesting(bool value) { testing = value; }
    void setControls(const ControlConfig& config) { mapper.setConfig(config); }
    const ControlConfig& controls() const { return mapper.configuration(); }
    // The shortcut's button or combination was pressed in this frame.
    bool shortcut(Shortcut id) const { return shortcutsFired[(size_t)id]; }
    // Buttons held, after the swaps (test screen).
    const ButtonSet& buttonState() const { return mapper.state(); }
    float stickAxis(int index) const { return index == 0 ? rawLeftX : index == 1 ? leftY : index == 2 ? rightX : rightY; }
    // Physical buttons pressed by a test script, merged with the real ones.
    void setInjected(const ButtonSet& value) { injected = value; }
    void beginCapture() { mapper.beginCapture(); }
    void cancelCapture() { mapper.cancelCapture(); }
    bool capturing() const { return mapper.capturing(); }
    bool captureResult(Chord& chord) { return mapper.captureResult(chord); }
    Chord captureProgress() const { return mapper.captureProgress(); }
    // L1 + R1 were held long enough to ask for the default controls.
    bool resetRequested() const { return mapper.resetRequested(); }
    InputMode inputMode() const { return virtualMouse.mode(); }
    bool virtualMouseActive() const { return virtualMouse.active(); }
    void drawVirtualMouse(const VirtualMouseConfig& config) const { virtualMouse.drawCursor(config); }
    void deactivateVirtualMouse() { virtualMouse.deactivate(); }

    float tuneAxis() const { return mouseMode ? 0.0f : leftX; }
    // Left stick Y, for scrolling menus (down is positive).
    float scrollAxis() const { return mouseMode ? 0.0f : leftYFiltered; }
    // Handheld-only: right stick X fine-tunes, Y zooms the spectrum. Always
    // 0 while the right stick drives the virtual mouse.
    float fineTuneAxis() const { return handheldOnly && !mouseMode ? rightXFiltered : 0.0f; }
    float zoomAxis() const { return handheldOnly && !mouseMode ? rightYFiltered : 0.0f; }
    // Without the desktop frontend, R1/R2, L1/L2 and the right stick are
    // receiver controls, and the virtual mouse is off until R3 turns it on.
    void setHandheldOnly(bool value) { handheldOnly = value; }
    // Handheld-only: the virtual mouse is on (R3). A clicks; R3, B, the
    // D-pad or MOUSE_IDLE_SECONDS without use turn it off.
    bool mouseModeActive() const { return mouseMode; }
    void setMouseMode(bool value);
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
    static constexpr float MOUSE_IDLE_SECONDS = 5.0f;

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
    InputMapper mapper;
    bool testing = false;
    ButtonSet injected;
    std::array<bool, SHORTCUT_COUNT> shortcutsFired{};
    float rawLeftX = 0.0f;
    bool gamepadConnected = false;
    float leftX = 0.0f;
    float leftY = 0.0f;
    float rightX = 0.0f;
    float rightY = 0.0f;
    float rightXFiltered = 0.0f;
    float rightYFiltered = 0.0f;
    float leftYFiltered = 0.0f;
    bool handheldOnly = false;
    bool mouseMode = false;
    float mouseIdle = 0.0f;
    // A button that turned the mouse off does nothing else until released.
    std::array<bool, static_cast<size_t>(Action::Count)> suppressed{};
    bool leftTriggerDown = false;
    bool rightTriggerDown = false;
    VirtualMouse virtualMouse;
    int fallbackJoystick = -1;
    GamepadMapping fallbackMapping;
    EvdevGamepad evdev;
    GamepadMapping evdevMapping;
};

}
