#pragma once

namespace handheld {

enum class InputMode {
    GamepadNavigation,
    VirtualMouse,
    PhysicalMouse
};

struct VirtualMouseConfig {
    bool enabled = true;
    float sensitivity = 1.0f;
    float deadzone = 0.15f;
    float acceleration = 1.0f;
    float cursorSize = 1.0f;
    bool autoHide = true;
};

class VirtualMouse {
public:
    void update(float deltaTime, float rightX, float rightY, float scrollY,
        bool leftButton, bool rightButton, bool navigationActivity,
        const VirtualMouseConfig& config);
    void drawCursor(const VirtualMouseConfig& config) const;
    void deactivate();
    // Shows the cursor and takes over the mouse at once, for an explicit
    // "mouse on" (R3). The first activation starts at the screen centre.
    void activate();

    InputMode mode() const { return inputMode; }
    bool active() const { return inputMode == InputMode::VirtualMouse; }
    bool visible() const { return active() && cursorVisible; }
    float x() const { return cursorX; }
    float y() const { return cursorY; }

private:
    static float filteredAxis(float value, float deadzone);
    void releaseButtons();

    InputMode inputMode = InputMode::GamepadNavigation;
    float cursorX = 0.0f;
    float cursorY = 0.0f;
    double lastSystemX = 0.0;
    double lastSystemY = 0.0;
    float idleTime = 0.0f;
    bool initialized = false;
    bool cursorVisible = false;
    bool sentLeftButton = false;
    bool sentRightButton = false;
    bool buttonsWereDown = false;
    // Set when a press only revealed the cursor; cleared once all buttons are up.
    bool revealHold = false;
};

}
