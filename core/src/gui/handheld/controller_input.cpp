#include "controller_input.h"

#include <imgui.h>
#include <algorithm>
#include <cmath>

#ifndef __ANDROID__
#include <GLFW/glfw3.h>
#endif

namespace handheld {

static float filterAxis(float value, float deadzone) {
    float magnitude = std::abs(value);
    if (magnitude <= deadzone) { return 0.0f; }
    float scaled = (magnitude - deadzone) / std::max(0.01f, 1.0f - deadzone);
    return std::copysign(std::min(scaled, 1.0f), value);
}

// GLFW reports triggers from -1 (released) to +1 (fully pressed). Separate
// press/release thresholds keep a half-pressed trigger from chattering.
static bool triggerDown(float value, bool wasDown) {
    return wasDown ? value > 0.2f : value > 0.5f;
}

void ControllerInput::set(Action action, bool isDown, float deltaTime) {
    ButtonState& state = buttons[static_cast<size_t>(action)];
    state.pressed = isDown && !state.down;
    state.released = !isDown && state.down;
    state.repeated = state.pressed;
    state.longPressed = false;

    if (isDown) {
        if (!state.down) {
            state.heldFor = 0.0f;
            state.nextRepeat = 0.32f;
            state.longFired = false;
        }
        else {
            state.heldFor += deltaTime;
            if (state.heldFor >= state.nextRepeat) {
                state.repeated = true;
                state.nextRepeat += 0.095f;
            }
            if (!state.longFired && state.heldFor >= LONG_PRESS_SECONDS) {
                state.longPressed = true;
                state.longFired = true;
            }
        }
    }
    else {
        state.heldFor = 0.0f;
        state.nextRepeat = 0.32f;
    }
    state.down = isDown;
}

void ControllerInput::update(float deltaTime, float deadzone, const VirtualMouseConfig& mouseConfig, bool focusNavigation) {
    std::array<bool, static_cast<size_t>(Action::Count)> values{};
    leftX = leftY = rightX = rightY = rightXFiltered = rightYFiltered = leftYFiltered = 0.0f;
    gamepadConnected = false;
    bool leftClick = false;
    bool rightClick = false;

#ifndef __ANDROID__
    GLFWgamepadstate pad{};
    for (int joystick = GLFW_JOYSTICK_1; joystick <= GLFW_JOYSTICK_LAST; ++joystick) {
        if (glfwJoystickIsGamepad(joystick) && glfwGetGamepadState(joystick, &pad)) {
            gamepadConnected = true;
            break;
        }
    }
    if (!gamepadConnected && fallbackJoystick >= 0 && glfwJoystickPresent(fallbackJoystick)) {
        int axisCount = 0;
        int buttonCount = 0;
        int hatCount = 0;
        const float* axes = glfwGetJoystickAxes(fallbackJoystick, &axisCount);
        const unsigned char* rawButtons = glfwGetJoystickButtons(fallbackJoystick, &buttonCount);
        const unsigned char* hats = glfwGetJoystickHats(fallbackJoystick, &hatCount);
        if (axes || rawButtons) {
            GamepadState state = applyMapping(fallbackMapping, axes, axes ? axisCount : 0,
                rawButtons, rawButtons ? buttonCount : 0, hats, hats ? hatCount : 0);
            std::copy(state.buttons.begin(), state.buttons.end(), pad.buttons);
            std::copy(state.axes.begin(), state.axes.end(), pad.axes);
            gamepadConnected = true;
        }
    }
    if (!gamepadConnected && evdev.isOpen() && evdev.poll()) {
        GamepadState state = applyMapping(evdevMapping, evdev.axes().data(), (int)evdev.axes().size(),
            evdev.buttons().data(), (int)evdev.buttons().size(), evdev.hats().data(), (int)evdev.hats().size());
        std::copy(state.buttons.begin(), state.buttons.end(), pad.buttons);
        std::copy(state.axes.begin(), state.axes.end(), pad.axes);
        gamepadConnected = true;
    }

    if (gamepadConnected) {
        auto button = [&](int id) { return pad.buttons[id] == GLFW_PRESS; };
        values[(size_t)Action::Up] = button(GLFW_GAMEPAD_BUTTON_DPAD_UP);
        values[(size_t)Action::Down] = button(GLFW_GAMEPAD_BUTTON_DPAD_DOWN);
        values[(size_t)Action::Left] = button(GLFW_GAMEPAD_BUTTON_DPAD_LEFT);
        values[(size_t)Action::Right] = button(GLFW_GAMEPAD_BUTTON_DPAD_RIGHT);
        values[(size_t)Action::Confirm] = button(GLFW_GAMEPAD_BUTTON_A);
        values[(size_t)Action::Back] = button(GLFW_GAMEPAD_BUTTON_B);
        values[(size_t)Action::Alt] = button(GLFW_GAMEPAD_BUTTON_X);
        values[(size_t)Action::Favorite] = button(GLFW_GAMEPAD_BUTTON_Y);
        values[(size_t)Action::Menu] = button(GLFW_GAMEPAD_BUTTON_START);
        values[(size_t)Action::Mute] = button(GLFW_GAMEPAD_BUTTON_BACK);
        leftTriggerDown = triggerDown(pad.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER], leftTriggerDown);
        rightTriggerDown = triggerDown(pad.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER], rightTriggerDown);
        if (handheldOnly) {
            values[(size_t)Action::MemoryPrevious] = button(GLFW_GAMEPAD_BUTTON_LEFT_BUMPER);
            values[(size_t)Action::MemoryNext] = leftTriggerDown;
            values[(size_t)Action::SeekUp] = button(GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER);
            values[(size_t)Action::SeekDown] = rightTriggerDown;
            values[(size_t)Action::MouseToggle] = button(GLFW_GAMEPAD_BUTTON_RIGHT_THUMB);
        }
        else {
            values[(size_t)Action::VolumeUp] = button(GLFW_GAMEPAD_BUTTON_LEFT_BUMPER);
            values[(size_t)Action::VolumeDown] = leftTriggerDown;
            // Mouse buttons sit under the right index finger, next to the right stick.
            leftClick = rightTriggerDown;
            rightClick = button(GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER);
        }
        leftX = filterAxis(pad.axes[GLFW_GAMEPAD_AXIS_LEFT_X], deadzone);
        leftY = pad.axes[GLFW_GAMEPAD_AXIS_LEFT_Y];
        rightX = pad.axes[GLFW_GAMEPAD_AXIS_RIGHT_X];
        rightY = pad.axes[GLFW_GAMEPAD_AXIS_RIGHT_Y];
        rightXFiltered = filterAxis(rightX, deadzone);
        rightYFiltered = filterAxis(rightY, deadzone);
        leftYFiltered = filterAxis(leftY, deadzone);
    }
    else {
        leftTriggerDown = false;
        rightTriggerDown = false;
    }
#endif

    // Always merge keyboard input with the native gamepad. PortMaster's
    // gptokeyb can translate only some X55 buttons (notably Start) even while
    // GLFW sees the same controller. The default gptk only maps buttons to
    // keys with the same meaning, so OR-ing never produces a second action.
    values[(size_t)Action::Up] |= ImGui::IsKeyDown(ImGuiKey_UpArrow);
    values[(size_t)Action::Down] |= ImGui::IsKeyDown(ImGuiKey_DownArrow);
    values[(size_t)Action::Left] |= ImGui::IsKeyDown(ImGuiKey_LeftArrow);
    values[(size_t)Action::Right] |= ImGui::IsKeyDown(ImGuiKey_RightArrow);
    values[(size_t)Action::Confirm] |= ImGui::IsKeyDown(ImGuiKey_Enter);
    values[(size_t)Action::Back] |= ImGui::IsKeyDown(ImGuiKey_Escape);
    values[(size_t)Action::Alt] |= ImGui::IsKeyDown(ImGuiKey_X);
    values[(size_t)Action::Favorite] |= ImGui::IsKeyDown(ImGuiKey_P);
    values[(size_t)Action::Menu] |= ImGui::IsKeyDown(ImGuiKey_M);
    // F1 rather than End: End is Start/Stop in the desktop frontend.
    values[(size_t)Action::Mute] |= ImGui::IsKeyDown(ImGuiKey_F1);
    values[(size_t)Action::StepDown] |= ImGui::IsKeyDown(ImGuiKey_PageDown);
    values[(size_t)Action::StepUp] |= ImGui::IsKeyDown(ImGuiKey_PageUp);
    values[(size_t)Action::VolumeDown] |= ImGui::IsKeyDown(ImGuiKey_Minus);
    values[(size_t)Action::VolumeUp] |= ImGui::IsKeyDown(ImGuiKey_Equal);
    // gptokeyb mirrors the handheld-only buttons with the same meaning:
    // R1/R2 as F5/F6, L1/L2 as F7/F8, R3 as F12.
    if (handheldOnly) {
        values[(size_t)Action::SeekUp] |= ImGui::IsKeyDown(ImGuiKey_F5);
        values[(size_t)Action::SeekDown] |= ImGui::IsKeyDown(ImGuiKey_F6);
        values[(size_t)Action::MemoryPrevious] |= ImGui::IsKeyDown(ImGuiKey_F7);
        values[(size_t)Action::MemoryNext] |= ImGui::IsKeyDown(ImGuiKey_F8);
        values[(size_t)Action::MouseToggle] |= ImGui::IsKeyDown(ImGuiKey_F12);
    }
    else {
        values[(size_t)Action::VolumeDown] |= ImGui::IsKeyDown(ImGuiKey_Minus);
        values[(size_t)Action::VolumeUp] |= ImGui::IsKeyDown(ImGuiKey_Equal);
    }

    VirtualMouseConfig effectiveMouse = mouseConfig;
    bool navigationActivity = false;
    if (handheldOnly) {
        // A button that ended mouse mode stays inert until it is released.
        for (size_t i = 0; i < values.size(); ++i) {
            if (!values[i]) { suppressed[i] = false; }
            if (suppressed[i]) { values[i] = false; }
        }
        auto edge = [&](Action action) { return values[(size_t)action] && !buttons[(size_t)action].down; };
        auto consume = [&](Action action) {
            suppressed[(size_t)action] = true;
            values[(size_t)action] = false;
        };
        bool toggle = edge(Action::MouseToggle);
        if (mouseMode) {
            bool leave = toggle;
            for (Action action : { Action::Back, Action::Up, Action::Down, Action::Left, Action::Right }) {
                if (edge(action)) {
                    leave = true;
                    consume(action);
                }
            }
            bool used = rightXFiltered != 0.0f || rightYFiltered != 0.0f || leftYFiltered != 0.0f || values[(size_t)Action::Confirm];
            mouseIdle = used ? 0.0f : mouseIdle + deltaTime;
            if (leave || mouseIdle >= MOUSE_IDLE_SECONDS) { setMouseMode(false); }
        }
        else if (toggle) {
            setMouseMode(true);
        }
        if (toggle) { consume(Action::MouseToggle); }
        if (mouseMode) {
            // A is the mouse button: it must not also confirm the focused row.
            leftClick = values[(size_t)Action::Confirm];
            rightClick = false;
            values[(size_t)Action::Confirm] = false;
        }
        effectiveMouse.enabled = mouseMode;
        effectiveMouse.autoHide = false;
    }
    else {
        // Volume and mute are not navigation: they must not hide the cursor.
        navigationActivity = focusNavigation && (values[(size_t)Action::Up] || values[(size_t)Action::Down] ||
            values[(size_t)Action::Left] || values[(size_t)Action::Right] ||
            values[(size_t)Action::Confirm] || values[(size_t)Action::Back] ||
            values[(size_t)Action::Alt] || values[(size_t)Action::Favorite] ||
            values[(size_t)Action::Menu] || values[(size_t)Action::StepDown] ||
            values[(size_t)Action::StepUp]);
    }
    virtualMouse.update(deltaTime, rightX, rightY, leftY, leftClick, rightClick,
        navigationActivity, effectiveMouse);

    for (size_t i = 0; i < values.size(); ++i) {
        set(static_cast<Action>(i), values[i], deltaTime);
    }
}

void ControllerInput::setMouseMode(bool value) {
    if (value == mouseMode) { return; }
    mouseMode = value;
    mouseIdle = 0.0f;
    if (value) { virtualMouse.activate(); }
    else { virtualMouse.deactivate(); }
}

bool ControllerInput::pressed(Action action) const {
    return buttons[static_cast<size_t>(action)].pressed;
}

bool ControllerInput::repeated(Action action) const {
    return buttons[static_cast<size_t>(action)].repeated;
}

bool ControllerInput::down(Action action) const {
    return buttons[static_cast<size_t>(action)].down;
}

bool ControllerInput::tapped(Action action) const {
    const ButtonState& state = buttons[static_cast<size_t>(action)];
    return state.released && !state.longFired;
}

bool ControllerInput::longPressed(Action action) const {
    return buttons[static_cast<size_t>(action)].longPressed;
}

}
