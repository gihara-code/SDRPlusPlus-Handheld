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

void ControllerInput::set(Action action, bool isDown, float deltaTime) {
    ButtonState& state = buttons[static_cast<size_t>(action)];
    state.pressed = isDown && !state.down;
    state.repeated = state.pressed;

    if (isDown) {
        if (!state.down) {
            state.heldFor = 0.0f;
            state.nextRepeat = 0.32f;
        }
        else {
            state.heldFor += deltaTime;
            if (state.heldFor >= state.nextRepeat) {
                state.repeated = true;
                state.nextRepeat += 0.095f;
            }
        }
    }
    else {
        state.heldFor = 0.0f;
        state.nextRepeat = 0.32f;
    }
    state.down = isDown;
}

void ControllerInput::update(float deltaTime, float deadzone, const VirtualMouseConfig& mouseConfig) {
    std::array<bool, static_cast<size_t>(Action::Count)> values{};
    leftX = leftY = rightX = rightY = 0.0f;
    gamepadConnected = false;
    bool rawConfirm = false;
    bool rawRightClick = false;

#ifndef __ANDROID__
    GLFWgamepadstate pad{};
    for (int joystick = GLFW_JOYSTICK_1; joystick <= GLFW_JOYSTICK_LAST; ++joystick) {
        if (glfwJoystickIsGamepad(joystick) && glfwGetGamepadState(joystick, &pad)) {
            gamepadConnected = true;
            break;
        }
    }

    if (gamepadConnected) {
        auto button = [&](int id) { return pad.buttons[id] == GLFW_PRESS; };
        values[(size_t)Action::Up] = button(GLFW_GAMEPAD_BUTTON_DPAD_UP);
        values[(size_t)Action::Down] = button(GLFW_GAMEPAD_BUTTON_DPAD_DOWN);
        values[(size_t)Action::Left] = button(GLFW_GAMEPAD_BUTTON_DPAD_LEFT);
        values[(size_t)Action::Right] = button(GLFW_GAMEPAD_BUTTON_DPAD_RIGHT);
        rawConfirm = button(GLFW_GAMEPAD_BUTTON_A);
        rawRightClick = button(GLFW_GAMEPAD_BUTTON_RIGHT_THUMB);
        values[(size_t)Action::Back] = button(GLFW_GAMEPAD_BUTTON_B);
        values[(size_t)Action::Alt] = button(GLFW_GAMEPAD_BUTTON_X);
        values[(size_t)Action::Favorite] = button(GLFW_GAMEPAD_BUTTON_Y);
        values[(size_t)Action::Menu] = button(GLFW_GAMEPAD_BUTTON_START);
        values[(size_t)Action::Mute] = button(GLFW_GAMEPAD_BUTTON_BACK);
        values[(size_t)Action::StepDown] = button(GLFW_GAMEPAD_BUTTON_LEFT_BUMPER);
        values[(size_t)Action::StepUp] = button(GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER);
        values[(size_t)Action::VolumeDown] = pad.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] > 0.35f;
        values[(size_t)Action::VolumeUp] = pad.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] > 0.35f;
        leftX = filterAxis(pad.axes[GLFW_GAMEPAD_AXIS_LEFT_X], deadzone);
        leftY = pad.axes[GLFW_GAMEPAD_AXIS_LEFT_Y];
        rightX = pad.axes[GLFW_GAMEPAD_AXIS_RIGHT_X];
        rightY = pad.axes[GLFW_GAMEPAD_AXIS_RIGHT_Y];
    }
#endif

    // Always merge keyboard input with the native gamepad. PortMaster's
    // gptokeyb can translate only some X55 buttons (notably Start) even while
    // GLFW sees the same controller. OR-ing the states preserves that fallback
    // without producing a second logical press.
    values[(size_t)Action::Up] |= ImGui::IsKeyDown(ImGuiKey_UpArrow);
    values[(size_t)Action::Down] |= ImGui::IsKeyDown(ImGuiKey_DownArrow);
    values[(size_t)Action::Left] |= ImGui::IsKeyDown(ImGuiKey_LeftArrow);
    values[(size_t)Action::Right] |= ImGui::IsKeyDown(ImGuiKey_RightArrow);
    rawConfirm |= ImGui::IsKeyDown(ImGuiKey_Enter);
    values[(size_t)Action::Back] |= ImGui::IsKeyDown(ImGuiKey_Escape);
    values[(size_t)Action::Alt] |= ImGui::IsKeyDown(ImGuiKey_X);
    values[(size_t)Action::Favorite] |= ImGui::IsKeyDown(ImGuiKey_P);
    values[(size_t)Action::Menu] |= ImGui::IsKeyDown(ImGuiKey_M);
    values[(size_t)Action::Mute] |= ImGui::IsKeyDown(ImGuiKey_End);
    values[(size_t)Action::StepDown] |= ImGui::IsKeyDown(ImGuiKey_PageDown);
    values[(size_t)Action::StepUp] |= ImGui::IsKeyDown(ImGuiKey_PageUp);
    values[(size_t)Action::VolumeDown] |= ImGui::IsKeyDown(ImGuiKey_Minus);
    values[(size_t)Action::VolumeUp] |= ImGui::IsKeyDown(ImGuiKey_Equal);

    bool navigationActivity = values[(size_t)Action::Up] || values[(size_t)Action::Down] ||
        values[(size_t)Action::Left] || values[(size_t)Action::Right] ||
        values[(size_t)Action::Back] || values[(size_t)Action::Alt] ||
        values[(size_t)Action::Favorite] || values[(size_t)Action::Menu] ||
        values[(size_t)Action::StepDown] || values[(size_t)Action::StepUp];
    bool wasVirtualMouseActive = virtualMouse.active();
    virtualMouse.update(deltaTime, rightX, rightY, leftY, rawConfirm, rawRightClick,
        navigationActivity, mouseConfig);
    if (rawConfirm && (wasVirtualMouseActive || virtualMouse.active())) {
        confirmSuppressedUntilRelease = true;
    }
    else if (!rawConfirm) {
        confirmSuppressedUntilRelease = false;
    }
    values[(size_t)Action::Confirm] = rawConfirm && !virtualMouse.active() && !confirmSuppressedUntilRelease;

    for (size_t i = 0; i < values.size(); ++i) {
        set(static_cast<Action>(i), values[i], deltaTime);
    }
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

}
