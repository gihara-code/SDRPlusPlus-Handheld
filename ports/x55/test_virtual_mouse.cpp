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

void resetGamepad() {
    fakeGamepad = GLFWgamepadstate{};
    // GLFW reports released triggers as -1.
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] = -1.0f;
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] = -1.0f;
}
}

extern "C" int glfwJoystickIsGamepad(int joystick) {
    return joystick == GLFW_JOYSTICK_1 ? GLFW_TRUE : GLFW_FALSE;
}

// Raw joystick access is only used for pads without a GLFW mapping.
extern "C" int glfwJoystickPresent(int) { return GLFW_FALSE; }
extern "C" const float* glfwGetJoystickAxes(int, int* count) { *count = 0; return nullptr; }
extern "C" const unsigned char* glfwGetJoystickButtons(int, int* count) { *count = 0; return nullptr; }
extern "C" const unsigned char* glfwGetJoystickHats(int, int* count) { *count = 0; return nullptr; }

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
    resetGamepad();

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

    // With the cursor visible, the left button (R2) clicks at once and
    // movement while it is held is an ordinary drag.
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

    // The right button (R1) feeds the right mouse button with matching down/up transitions.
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

    // Moving the stick again continues from the physical mouse position.
    mouse.update(0.016f, 0.5f, 0.0f, 0.0f, false, false, false, config);
    assert(mouse.visible());
    assert(std::abs(mouse.x() - (float)systemMouseX) < 0.01f);
    assert(mouse.x() >= 660.0f);

    // Cursor visibility times out.
    mouse.update(3.1f, 0.0f, 0.0f, 0.0f, false, false, false, config);
    assert(!mouse.visible());

    // A press on the hidden cursor only reveals it; it must not click.
    mouse.update(0.016f, 0.0f, 0.0f, 0.0f, true, false, false, config);
    advanceFrame();
    assert(mouse.visible());
    assert(!io.MouseDown[ImGuiMouseButton_Left]);
    // Holding that press still does not click...
    mouse.update(0.016f, 0.0f, 0.0f, 0.0f, true, false, false, config);
    advanceFrame();
    assert(!io.MouseDown[ImGuiMouseButton_Left]);
    // ...the next press does.
    mouse.update(0.016f, 0.0f, 0.0f, 0.0f, false, false, false, config);
    mouse.update(0.016f, 0.0f, 0.0f, 0.0f, true, false, false, config);
    advanceFrame();
    assert(io.MouseDown[ImGuiMouseButton_Left]);
    mouse.update(0.016f, 0.0f, 0.0f, 0.0f, false, false, false, config);
    advanceFrame();
    assert(!io.MouseDown[ImGuiMouseButton_Left]);

    // The same applies to the right button, even from navigation mode.
    mouse.update(0.016f, 0.0f, 0.0f, 0.0f, false, false, true, config);
    assert(!mouse.visible());
    mouse.update(0.016f, 0.0f, 0.0f, 0.0f, false, true, false, config);
    advanceFrame();
    assert(mouse.active() && mouse.visible());
    assert(!io.MouseDown[ImGuiMouseButton_Right]);
    mouse.update(0.016f, 0.0f, 0.0f, 0.0f, false, false, false, config);

    // Screen-size changes always clamp the cursor.
    io.DisplaySize = ImVec2(100.0f, 80.0f);
    mouse.update(1.0f, 1.0f, 1.0f, 0.0f, false, false, false, config);
    assert(mouse.x() == 99.0f && mouse.y() == 79.0f);
    io.DisplaySize = ImVec2(1280.0f, 720.0f);

    config.enabled = false;
    mouse.update(0.016f, 0.0f, 0.0f, 0.0f, false, false, false, config);
    assert(!mouse.active() && !mouse.visible());

    // Re-enabled with a press in the same frame as the stick: the cursor was
    // hidden, so the press only reveals it.
    config.enabled = true;
    mouse.update(0.016f, 0.5f, 0.0f, 0.0f, true, false, false, config);
    advanceFrame();
    assert(mouse.visible() && !io.MouseDown[ImGuiMouseButton_Left]);
    mouse.update(0.016f, 0.0f, 0.0f, 0.0f, false, false, false, config);
    mouse.update(0.016f, 0.0f, 0.0f, 0.0f, true, false, false, config);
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
    // A short press is a tap.
    assert(controller.tapped(handheld::Action::Menu));

    // Holding Start fires one long press and no tap on release.
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_START] = GLFW_PRESS;
    controller.update(0.016f, 0.18f, config);
    assert(controller.pressed(handheld::Action::Menu));
    int longPresses = 0;
    for (int i = 0; i < 15; ++i) {
        controller.update(0.1f, 0.18f, config);
        if (controller.longPressed(handheld::Action::Menu)) { longPresses++; }
    }
    assert(longPresses == 1);
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_START] = GLFW_RELEASE;
    controller.update(0.016f, 0.18f, config);
    assert(!controller.down(handheld::Action::Menu));
    assert(!controller.tapped(handheld::Action::Menu));

    // L1 raises and L2 lowers the volume; the trigger has hysteresis.
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_LEFT_BUMPER] = GLFW_PRESS;
    controller.update(0.016f, 0.18f, config);
    assert(controller.pressed(handheld::Action::VolumeUp));
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_LEFT_BUMPER] = GLFW_RELEASE;
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] = 1.0f;
    controller.update(0.016f, 0.18f, config);
    assert(controller.pressed(handheld::Action::VolumeDown));
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] = 0.3f;
    controller.update(0.016f, 0.18f, config);
    assert(controller.down(handheld::Action::VolumeDown));
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] = 0.1f;
    controller.update(0.016f, 0.18f, config);
    assert(!controller.down(handheld::Action::VolumeDown));
    // Volume is not navigation, and L1/R1 no longer change the step.
    assert(!controller.down(handheld::Action::StepUp));
    resetGamepad();
    controller.update(0.016f, 0.18f, config);

    // R2 is the left mouse button: the first pull reveals, the second clicks.
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] = 1.0f;
    controller.update(0.016f, 0.18f, config);
    advanceFrame();
    assert(controller.virtualMouseActive());
    assert(!io.MouseDown[ImGuiMouseButton_Left]);
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] = -1.0f;
    controller.update(0.016f, 0.18f, config);
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] = 1.0f;
    controller.update(0.016f, 0.18f, config);
    advanceFrame();
    assert(io.MouseDown[ImGuiMouseButton_Left]);
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] = -1.0f;
    controller.update(0.016f, 0.18f, config);
    advanceFrame();
    assert(!io.MouseDown[ImGuiMouseButton_Left]);

    // R1 is the right mouse button while the cursor is visible.
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER] = GLFW_PRESS;
    controller.update(0.016f, 0.18f, config);
    advanceFrame();
    assert(io.MouseDown[ImGuiMouseButton_Right]);
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER] = GLFW_RELEASE;
    controller.update(0.016f, 0.18f, config);
    advanceFrame();
    assert(!io.MouseDown[ImGuiMouseButton_Right]);

    // In the desktop frontend the D-pad does not hide the cursor...
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_DPAD_DOWN] = GLFW_PRESS;
    controller.update(0.016f, 0.18f, config, false);
    assert(controller.virtualMouseActive());
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_DPAD_DOWN] = GLFW_RELEASE;
    controller.update(0.016f, 0.18f, config, false);

    // ...while in the handheld frontend A confirms and restores focus mode.
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_A] = GLFW_PRESS;
    controller.update(0.016f, 0.18f, config);
    assert(controller.pressed(handheld::Action::Confirm));
    assert(controller.inputMode() == handheld::InputMode::GamepadNavigation);
    advanceFrame();
    assert(!io.MouseDown[ImGuiMouseButton_Left]);
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_A] = GLFW_RELEASE;
    controller.update(0.016f, 0.18f, config);
    // The X55 keeps R1/R2 as mouse buttons and the right stick as a cursor.
    assert(!controller.down(handheld::Action::SeekUp) && !controller.down(handheld::Action::SeekDown));
    assert(controller.fineTuneAxis() == 0.0f && controller.zoomAxis() == 0.0f);

    // Handheld-only ports (R35S/R36S): R1 seeks up, R2 seeks down, the right
    // stick fine-tunes and zooms, and nothing reaches the mouse.
    handheld::ControllerInput handheldOnly;
    handheldOnly.setHandheldOnly(true);
    resetGamepad();
    handheldOnly.update(0.016f, 0.18f, config);
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER] = GLFW_PRESS;
    handheldOnly.update(0.016f, 0.18f, config);
    advanceFrame();
    assert(handheldOnly.pressed(handheld::Action::SeekUp));
    assert(!handheldOnly.down(handheld::Action::SeekDown));
    assert(!io.MouseDown[ImGuiMouseButton_Right]);
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER] = GLFW_RELEASE;
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] = 1.0f;
    handheldOnly.update(0.016f, 0.18f, config);
    advanceFrame();
    assert(handheldOnly.pressed(handheld::Action::SeekDown));
    assert(!handheldOnly.down(handheld::Action::SeekUp));
    assert(!io.MouseDown[ImGuiMouseButton_Left]);
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] = -1.0f;
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_RIGHT_X] = 1.0f;
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_RIGHT_Y] = -0.1f;
    handheldOnly.update(0.016f, 0.18f, config);
    assert(handheldOnly.fineTuneAxis() == 1.0f);
    assert(handheldOnly.zoomAxis() == 0.0f); // inside the deadzone
    assert(!handheldOnly.virtualMouseActive());
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_RIGHT_X] = 0.0f;
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_RIGHT_Y] = -1.0f;
    handheldOnly.update(0.016f, 0.18f, config);
    assert(handheldOnly.zoomAxis() == -1.0f);
    assert(!handheldOnly.virtualMouseActive());
    resetGamepad();
    handheldOnly.update(0.016f, 0.18f, config);
    // gptokeyb mirrors R1/R2 as F5/F6.
    io.AddKeyEvent(ImGuiKey_F6, true);
    advanceFrame();
    handheldOnly.update(0.016f, 0.18f, config);
    assert(handheldOnly.pressed(handheld::Action::SeekDown));
    io.AddKeyEvent(ImGuiKey_F6, false);
    advanceFrame();
    handheldOnly.update(0.016f, 0.18f, config);

    // L1/L2 walk the memories; volume belongs to the system's buttons.
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_LEFT_BUMPER] = GLFW_PRESS;
    handheldOnly.update(0.016f, 0.18f, config);
    assert(handheldOnly.pressed(handheld::Action::MemoryPrevious));
    assert(!handheldOnly.down(handheld::Action::VolumeUp));
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_LEFT_BUMPER] = GLFW_RELEASE;
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] = 1.0f;
    handheldOnly.update(0.016f, 0.18f, config);
    assert(handheldOnly.pressed(handheld::Action::MemoryNext));
    assert(!handheldOnly.down(handheld::Action::VolumeDown));
    resetGamepad();
    handheldOnly.update(0.016f, 0.18f, config);

    // R3 turns the mouse on: the right stick moves the cursor instead of
    // fine-tuning, and A clicks without confirming the focused row.
    auto pressR3 = [&]() {
        fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_RIGHT_THUMB] = GLFW_PRESS;
        handheldOnly.update(0.016f, 0.18f, config);
        fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_RIGHT_THUMB] = GLFW_RELEASE;
        handheldOnly.update(0.016f, 0.18f, config);
    };
    pressR3();
    assert(handheldOnly.mouseModeActive() && handheldOnly.virtualMouseActive());
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_RIGHT_X] = 1.0f;
    handheldOnly.update(0.1f, 0.18f, config);
    assert(handheldOnly.fineTuneAxis() == 0.0f);
    fakeGamepad.axes[GLFW_GAMEPAD_AXIS_RIGHT_X] = 0.0f;
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_A] = GLFW_PRESS;
    handheldOnly.update(0.016f, 0.18f, config);
    advanceFrame();
    assert(io.MouseDown[ImGuiMouseButton_Left]);
    assert(!handheldOnly.pressed(handheld::Action::Confirm));
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_A] = GLFW_RELEASE;
    handheldOnly.update(0.016f, 0.18f, config);
    advanceFrame();
    assert(!io.MouseDown[ImGuiMouseButton_Left]);

    // B turns it off and does nothing else, even while still held.
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_B] = GLFW_PRESS;
    handheldOnly.update(0.016f, 0.18f, config);
    assert(!handheldOnly.mouseModeActive() && !handheldOnly.virtualMouseActive());
    assert(!handheldOnly.pressed(handheld::Action::Back));
    handheldOnly.update(0.016f, 0.18f, config);
    assert(!handheldOnly.pressed(handheld::Action::Back) && !handheldOnly.down(handheld::Action::Back));
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_B] = GLFW_RELEASE;
    handheldOnly.update(0.016f, 0.18f, config);
    // The next B press is an ordinary Back.
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_B] = GLFW_PRESS;
    handheldOnly.update(0.016f, 0.18f, config);
    assert(handheldOnly.pressed(handheld::Action::Back));
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_B] = GLFW_RELEASE;
    handheldOnly.update(0.016f, 0.18f, config);

    // gptokeyb's F12 (R3) and the D-pad: on, then off without moving focus.
    io.AddKeyEvent(ImGuiKey_F12, true);
    advanceFrame();
    handheldOnly.update(0.016f, 0.18f, config);
    io.AddKeyEvent(ImGuiKey_F12, false);
    advanceFrame();
    handheldOnly.update(0.016f, 0.18f, config);
    assert(handheldOnly.mouseModeActive());
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_DPAD_DOWN] = GLFW_PRESS;
    handheldOnly.update(0.016f, 0.18f, config);
    assert(!handheldOnly.mouseModeActive());
    assert(!handheldOnly.pressed(handheld::Action::Down));
    fakeGamepad.buttons[GLFW_GAMEPAD_BUTTON_DPAD_DOWN] = GLFW_RELEASE;
    handheldOnly.update(0.016f, 0.18f, config);

    // Five seconds without use turn it off; R3 again also does.
    pressR3();
    assert(handheldOnly.mouseModeActive());
    for (int i = 0; i < 10; ++i) { handheldOnly.update(0.4f, 0.18f, config); }
    assert(handheldOnly.mouseModeActive());
    for (int i = 0; i < 3; ++i) { handheldOnly.update(0.4f, 0.18f, config); }
    assert(!handheldOnly.mouseModeActive());
    pressR3();
    pressR3();
    assert(!handheldOnly.mouseModeActive());

    ImGui::EndFrame();
    ImGui::DestroyContext();
    std::puts("PASS: virtual mouse, R2/R1 clicks with reveal, L1/L2 volume, Start long-press, merged gptokeyb input, handheld-only R1/R2 seek, L1/L2 memories, right stick, R3 mouse (A click, B/D-pad/idle off)");
    return 0;
}
