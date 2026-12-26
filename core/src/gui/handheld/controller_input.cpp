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
    leftX = leftY = rightX = rightY = rightXFiltered = rightYFiltered = leftYFiltered = rawLeftX = 0.0f;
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

    ButtonSet physical;
    auto hold = [&](Button id, bool value) {
        if (value) { physical.set((size_t)id); }
    };
    if (gamepadConnected) {
        auto button = [&](int id) { return pad.buttons[id] == GLFW_PRESS; };
        hold(Button::Up, button(GLFW_GAMEPAD_BUTTON_DPAD_UP));
        hold(Button::Down, button(GLFW_GAMEPAD_BUTTON_DPAD_DOWN));
        hold(Button::Left, button(GLFW_GAMEPAD_BUTTON_DPAD_LEFT));
        hold(Button::Right, button(GLFW_GAMEPAD_BUTTON_DPAD_RIGHT));
        hold(Button::A, button(GLFW_GAMEPAD_BUTTON_A));
        hold(Button::B, button(GLFW_GAMEPAD_BUTTON_B));
        hold(Button::X, button(GLFW_GAMEPAD_BUTTON_X));
        hold(Button::Y, button(GLFW_GAMEPAD_BUTTON_Y));
        hold(Button::Start, button(GLFW_GAMEPAD_BUTTON_START));
        hold(Button::Select, button(GLFW_GAMEPAD_BUTTON_BACK));
        hold(Button::Guide, button(GLFW_GAMEPAD_BUTTON_GUIDE));
        hold(Button::L1, button(GLFW_GAMEPAD_BUTTON_LEFT_BUMPER));
        hold(Button::R1, button(GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER));
        hold(Button::L3, button(GLFW_GAMEPAD_BUTTON_LEFT_THUMB));
        hold(Button::R3, button(GLFW_GAMEPAD_BUTTON_RIGHT_THUMB));
        leftTriggerDown = triggerDown(pad.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER], leftTriggerDown);
        rightTriggerDown = triggerDown(pad.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER], rightTriggerDown);
        hold(Button::L2, leftTriggerDown);
        hold(Button::R2, rightTriggerDown);
        rawLeftX = pad.axes[GLFW_GAMEPAD_AXIS_LEFT_X];
        leftX = filterAxis(rawLeftX, deadzone);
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
    // GLFW sees the same controller. The default gptk mirrors each button as
    // a key, so the keys stand for the physical buttons: merged here, before
    // any remapping, they never produce a second action.
    hold(Button::Up, ImGui::IsKeyDown(ImGuiKey_UpArrow));
    hold(Button::Down, ImGui::IsKeyDown(ImGuiKey_DownArrow));
    hold(Button::Left, ImGui::IsKeyDown(ImGuiKey_LeftArrow));
    hold(Button::Right, ImGui::IsKeyDown(ImGuiKey_RightArrow));
    hold(Button::A, ImGui::IsKeyDown(ImGuiKey_Enter));
    hold(Button::B, ImGui::IsKeyDown(ImGuiKey_Escape));
    hold(Button::X, ImGui::IsKeyDown(ImGuiKey_X));
    hold(Button::Y, ImGui::IsKeyDown(ImGuiKey_P));
    hold(Button::Start, ImGui::IsKeyDown(ImGuiKey_M));
    // F1 rather than End: End is Start/Stop in the desktop frontend.
    hold(Button::Select, ImGui::IsKeyDown(ImGuiKey_F1));
    // gptokeyb mirrors the handheld-only buttons with the same meaning:
    // R1/R2 as F5/F6, L1/L2 as F7/F8, R3 as F12.
    if (handheldOnly) {
        hold(Button::R1, ImGui::IsKeyDown(ImGuiKey_F5));
        hold(Button::R2, ImGui::IsKeyDown(ImGuiKey_F6));
        hold(Button::L1, ImGui::IsKeyDown(ImGuiKey_F7));
        hold(Button::L2, ImGui::IsKeyDown(ImGuiKey_F8));
        hold(Button::R3, ImGui::IsKeyDown(ImGuiKey_F12));
    }

    physical |= injected;
    InputMapper::Frame frame = mapper.update(physical, deltaTime);
    shortcutsFired = frame.shortcuts;
    auto held = [&](Function function) { return frame.functions[(size_t)function]; };
    values[(size_t)Action::Up] = frame.up;
    values[(size_t)Action::Down] = frame.down;
    values[(size_t)Action::Left] = frame.left;
    values[(size_t)Action::Right] = frame.right;
    values[(size_t)Action::Confirm] = held(Function::Confirm);
    values[(size_t)Action::Back] = held(Function::Back);
    values[(size_t)Action::Alt] = held(Function::Filter);
    values[(size_t)Action::Favorite] = held(Function::Memories);
    values[(size_t)Action::Menu] = held(Function::Menu);
    values[(size_t)Action::Mute] = held(Function::Mute);
    values[(size_t)Action::StepDown] |= ImGui::IsKeyDown(ImGuiKey_PageDown);
    values[(size_t)Action::StepUp] |= ImGui::IsKeyDown(ImGuiKey_PageUp);
    values[(size_t)Action::VolumeDown] |= ImGui::IsKeyDown(ImGuiKey_Minus);
    values[(size_t)Action::VolumeUp] |= ImGui::IsKeyDown(ImGuiKey_Equal);
    if (handheldOnly) {
        values[(size_t)Action::MemoryPrevious] = held(Function::MemoryPrevious);
        values[(size_t)Action::MemoryNext] = held(Function::MemoryNext);
        values[(size_t)Action::SeekUp] = held(Function::SeekUp);
        values[(size_t)Action::SeekDown] = held(Function::SeekDown);
        values[(size_t)Action::MouseToggle] = held(Function::Mouse);
    }
    else {
        // The desktop frontend keeps its fixed layout: volume on the left,
        // mouse buttons under the right index finger, next to the right stick.
        const ButtonSet& state = mapper.state();
        values[(size_t)Action::VolumeUp] |= state[(size_t)Button::L1];
        values[(size_t)Action::VolumeDown] |= state[(size_t)Button::L2];
        leftClick = state[(size_t)Button::R2];
        rightClick = state[(size_t)Button::R1];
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
        // Every button is just being tried out on the test screen.
        if (testing) { values[(size_t)Action::MouseToggle] = false; }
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
    // A button that served as the modifier of a combination must not also
    // count as tapped or long-pressed.
    auto spend = [&](Function function, Action action) {
        if (!frame.chordUsed[(size_t)function]) { return; }
        ButtonState& state = buttons[static_cast<size_t>(action)];
        state.longFired = true;
        state.longPressed = false;
    };
    spend(Function::Mute, Action::Mute);
    spend(Function::Menu, Action::Menu);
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
