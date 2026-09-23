#include <gui/handheld/virtual_mouse.h>
#include <gui/handheld/controller_input.h>

#include <backend.h>
#include <imgui.h>
#include <GLFW/glfw3.h>

#include <cassert>
#include <cmath>
#include <cstdio>

namespace {
double systemMouseX = 640.0;
double systemMouseY = 360.0;
GLFWgamepadstate fakeGamepad{};

void advanceFrame() {
    ImGui::EndFrame();
    ImGui::NewFrame();
}
}

extern "C" int glfwJoystickIsGamepad(int joystick) {
    return joystick == GLFW_JOYSTICK_1 ? GLFW_TRUE : GLFW_FALSE;
}

extern "C" int glfwGetGamepadState(int joystick, GLFWgamepadstate* state) {
    if (joystick != GLFW_JOYSTICK_1) { return GLFW_FALSE; }
    *state = fakeGamepad;
    return GLFW_TRUE;
}

namespace backend {
void getMouseScreenPos(double& x, double& y) {
    x = systemMouseX;
    y = systemMouseY;
}

void setMouseScreenPos(double x, double y) {
    systemMouseX = x;
    systemMouseY = y;
}
}

int main() {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(1280.0f, 720.0f);
    io.DeltaTime = 1.0f / 60.0f;
    unsigned char* pixels = nullptr;
    int width = 0;
    int height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    ImGui::NewFrame();

    handheld::VirtualMouseConfig config;
    handheld::VirtualMouse mouse;

    mouse.update(0.016f, 0.0f, 0.0f, 0.0f, false, false, false, config);
    assert(mouse.mode() == handheld::InputMode::GamepadNavigation);

    // Below the deadzone there is no mode switch or cursor movement.
    const float initialX = mouse.x();
    mouse.update(0.1f, 0.10f, 0.0f, 0.0f, false, false, false, config);
    assert(mouse.mode() == handheld::InputMode::GamepadNavigation);
    assert(std::abs(mouse.x() - initialX) < 0.01f);

    // Small input is precise, while full input reaches the configured maximum.
    mouse.update(0.1f, 0.20f, 0.0f, 0.0f, false, false, false, config);
    assert(mouse.mode() == handheld::InputMode::VirtualMouse);
    const float preciseDistance = mouse.x() - initialX;
    assert(preciseDistance > 0.0f && preciseDistance < 5.0f);
    const float beforeFastMove = mouse.x();
    mouse.update(0.1f, 1.0f, 0.0f, 0.0f, false, false, false, config);
    const float fastDistance = mouse.x() - beforeFastMove;
    assert(fastDistance > 130.0f && fastDistance < 140.0f);

    // A is a real held button, so movement while down is an ordinary drag.
    mouse.update(0.016f, 0.5f, 0.0f, 0.0f, true, false, false, config);
    advanceFrame();
    assert(io.MouseDown[ImGuiMouseButton_Left]);
    const float dragStart = mouse.x();
    mouse.update(0.1f, 0.7f, 0.0f, 0.0f, true, false, false, config);
    assert(mouse.x() > dragStart);
    advanceFrame();
    assert(io.MouseDown[ImGuiMouseButton_Left]);
    mouse.update(0.016f, 0.0f, 0.0f, 0.0f, false, false, false, config);
    advanceFrame();
    assert(!io.MouseDown[ImGuiMouseButton_Left]);

    // R3 feeds the right mouse button with matching down/up transitions.
    mouse.update(0.016f, 0.2f, 0.0f, 0.0f, false, true, false, config);
    advanceFrame();
    assert(io.MouseDown[ImGuiMouseButton_Right]);
    mouse.update(0.016f, 0.0f, 0.0f, 0.0f, false, false, false, config);
    advanceFrame();
    assert(!io.MouseDown[ImGuiMouseButton_Right]);

    // Left-stick up becomes positive vertical wheel input in mouse mode.
    mouse.update(0.1f, 0.0f, 0.0f, -1.0f, false, false, false, config);
    advanceFrame();
    assert(io.MouseWheel > 0.7f);

    // D-pad/navigation wins immediately and a physical mouse can take over.
    mouse.update(0.016f, 0.0f, 0.0f, 0.0f, false, false, true, config);
    assert(mouse.mode() == handheld::InputMode::GamepadNavigation);
    systemMouseX += 20.0;
    mouse.update(0.016f, 0.0f, 0.0f, 0.0f, false, false, false, config);
    assert(mouse.mode() == handheld::InputMode::PhysicalMouse);

    // Cursor visibility times out, and screen-size changes always clamp it.
    mouse.update(0.016f, 0.5f, 0.0f, 0.0f, false, false, false, config);
    assert(mouse.visible());
    mouse.update(3.1f, 0.0f, 0.0f, 0.0f, false, false, false, config);
    assert(!mouse.visible());
    io.DisplaySize = ImVec2(100.0f, 80.0f);
    mouse.update(1.0f, 1.0f, 1.0f, 0.0f, false, false, false, config);
    assert(mouse.x() == 99.0f && mouse.y() == 79.0f);

    config.enabled = false;
    mouse.update(0.016f, 0.0f, 0.0f, 0.0f, false, false, false, config);
    assert(!mouse.active() && !mouse.visible());

    config.enabled = true;
    mouse.update(0.016f, 0.5f, 0.0f, 0.0f, true, false, false, config);
    advanceFrame();
    assert(io.MouseDown[ImGuiMouseButton_Left]);
    mouse.deactivate();
    advanceFrame();
    assert(!mouse.active() && !io.MouseDown[ImGuiMouseButton_Left]);

    // gptokeyb keyboard events must remain active even if GLFW reports a
    // native gamepad. This is the path used by Start=M on the X55.
    handheld::ControllerInput controller;
    io.AddKeyEvent(ImGuiKey_M, true);
    advanceFrame();
    controller.update(0.016f, 0.18f, config);
    assert(controller.connected());
    assert(controller.pressed(handheld::Action::Menu));
    assert(controller.down(handheld::Action::Menu));
    advanceFrame();
    controller.update(0.016f, 0.18f, config);
    assert(!controller.pressed(handheld::Action::Menu));
    io.AddKeyEvent(ImGuiKey_M, false);
    advanceFrame();
    controller.update(0.016f, 0.18f, config);
    assert(!controller.down(handheld::Action::Menu));

    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_START] = GLFW_PRESS;
    controller.update(0.016f, 0.18f, config);
    assert(controller.pressed(handheld::Action::Menu));
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_START] = GLFW_RELEASE;
    controller.update(0.016f, 0.18f, config);
    assert(!controller.down(handheld::Action::Menu));

    ImGui::EndFrame();
    ImGui::DestroyContext();
    std::puts("PASS: virtual mouse logic and merged native/gptokeyb Start input");
    return 0;
}
