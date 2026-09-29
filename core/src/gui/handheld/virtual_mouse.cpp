#include "virtual_mouse.h"

#include <backend.h>
#include <imgui.h>
#include <algorithm>
#include <cmath>

namespace handheld {

namespace {
constexpr float MAX_HORIZONTAL_SPEED = 1350.0f;
constexpr float MAX_VERTICAL_SPEED = 1050.0f;
constexpr float WHEEL_UNITS_PER_SECOND = 8.0f;
constexpr float PHYSICAL_MOUSE_EPSILON = 1.5f;
constexpr float AUTO_HIDE_SECONDS = 3.0f;
}

float VirtualMouse::filteredAxis(float value, float deadzone) {
    float magnitude = std::abs(value);
    if (magnitude <= deadzone) { return 0.0f; }
    float normalized = (magnitude - deadzone) / std::max(0.01f, 1.0f - deadzone);
    return std::copysign(std::min(normalized, 1.0f), value);
}

void VirtualMouse::releaseButtons() {
    ImGuiIO& io = ImGui::GetIO();
    if (sentLeftButton) { io.AddMouseButtonEvent(ImGuiMouseButton_Left, false); }
    if (sentRightButton) { io.AddMouseButtonEvent(ImGuiMouseButton_Right, false); }
    sentLeftButton = false;
    sentRightButton = false;
}

void VirtualMouse::deactivate() {
    releaseButtons();
    inputMode = InputMode::GamepadNavigation;
    cursorVisible = false;
    idleTime = 0.0f;
    ImGui::SetMouseCursor(ImGuiMouseCursor_Arrow);
}

void VirtualMouse::activate() {
    ImGuiIO& io = ImGui::GetIO();
    // Before the first frame the display size is unknown: update() then
    // starts from the centre itself.
    if (!initialized && io.DisplaySize.x > 0.0f) {
        cursorX = io.DisplaySize.x * 0.5f;
        cursorY = io.DisplaySize.y * 0.5f;
        initialized = true;
    }
    inputMode = InputMode::VirtualMouse;
    cursorVisible = true;
    idleTime = 0.0f;
    revealHold = false;
    backend::setMouseScreenPos(cursorX, cursorY);
    io.AddMousePosEvent(cursorX, cursorY);
    lastSystemX = cursorX;
    lastSystemY = cursorY;
}

void VirtualMouse::update(float deltaTime, float rightX, float rightY, float scrollY,
        bool leftButton, bool rightButton, bool navigationActivity,
        const VirtualMouseConfig& config) {
    ImGuiIO& io = ImGui::GetIO();
    const float width = std::max(1.0f, io.DisplaySize.x);
    const float height = std::max(1.0f, io.DisplaySize.y);

    double systemX = 0.0;
    double systemY = 0.0;
    backend::getMouseScreenPos(systemX, systemY);
    systemX = std::clamp(systemX, 0.0, (double)(width - 1.0f));
    systemY = std::clamp(systemY, 0.0, (double)(height - 1.0f));

    if (!initialized) {
        cursorX = (float)systemX;
        cursorY = (float)systemY;
        if (cursorX == 0.0f && cursorY == 0.0f) {
            cursorX = width * 0.5f;
            cursorY = height * 0.5f;
        }
        lastSystemX = cursorX;
        lastSystemY = cursorY;
        initialized = true;
    }

    float xAxis = filteredAxis(rightX, config.deadzone);
    float yAxis = filteredAxis(rightY, config.deadzone);
    float wheelAxis = filteredAxis(scrollY, config.deadzone);
    bool stickMoved = xAxis != 0.0f || yAxis != 0.0f;
    bool physicalMoved = std::abs(systemX - lastSystemX) > PHYSICAL_MOUSE_EPSILON ||
        std::abs(systemY - lastSystemY) > PHYSICAL_MOUSE_EPSILON;
    bool anyButton = leftButton || rightButton;
    bool buttonEdge = anyButton && !buttonsWereDown;
    bool wasVisible = visible();
    buttonsWereDown = anyButton;

    if (!config.enabled) {
        revealHold = false;
        releaseButtons();
        inputMode = physicalMoved ? InputMode::PhysicalMouse : InputMode::GamepadNavigation;
        cursorVisible = false;
        cursorX = (float)systemX;
        cursorY = (float)systemY;
        lastSystemX = systemX;
        lastSystemY = systemY;
        return;
    }

    // Navigation has priority so a D-pad press always restores logical focus.
    if (navigationActivity) {
        if (inputMode == InputMode::VirtualMouse) { releaseButtons(); }
        inputMode = InputMode::GamepadNavigation;
        cursorVisible = false;
    }
    else if (stickMoved || buttonEdge) {
        // Continue from wherever a physical mouse left the system cursor.
        if (inputMode == InputMode::PhysicalMouse) {
            cursorX = (float)systemX;
            cursorY = (float)systemY;
        }
        inputMode = InputMode::VirtualMouse;
        cursorVisible = true;
        idleTime = 0.0f;
    }
    else if (physicalMoved) {
        if (inputMode == InputMode::VirtualMouse) { releaseButtons(); }
        inputMode = InputMode::PhysicalMouse;
        cursorVisible = false;
        cursorX = (float)systemX;
        cursorY = (float)systemY;
    }

    // A press on a hidden cursor only reveals it, so the user never clicks
    // something they cannot see. Clicks start with the next press.
    if (buttonEdge && !wasVisible) { revealHold = true; }
    if (!anyButton) { revealHold = false; }
    leftButton = leftButton && !revealHold;
    rightButton = rightButton && !revealHold;

    if (inputMode == InputMode::VirtualMouse) {
        float curve = std::clamp(config.acceleration, 0.5f, 2.5f) + 1.0f;
        float velocityX = std::copysign(std::pow(std::abs(xAxis), curve), xAxis) * MAX_HORIZONTAL_SPEED * config.sensitivity;
        float velocityY = std::copysign(std::pow(std::abs(yAxis), curve), yAxis) * MAX_VERTICAL_SPEED * config.sensitivity;
        cursorX = std::clamp(cursorX + velocityX * deltaTime, 0.0f, width - 1.0f);
        cursorY = std::clamp(cursorY + velocityY * deltaTime, 0.0f, height - 1.0f);

        backend::setMouseScreenPos(cursorX, cursorY);
        io.AddMousePosEvent(cursorX, cursorY);

        if (leftButton != sentLeftButton) {
            io.AddMouseButtonEvent(ImGuiMouseButton_Left, leftButton);
            sentLeftButton = leftButton;
        }
        if (rightButton != sentRightButton) {
            io.AddMouseButtonEvent(ImGuiMouseButton_Right, rightButton);
            sentRightButton = rightButton;
        }
        if (leftButton || rightButton) {
            cursorVisible = true;
            idleTime = 0.0f;
        }

        if (wheelAxis != 0.0f) {
            io.AddMouseWheelEvent(0.0f, -wheelAxis * WHEEL_UNITS_PER_SECOND * deltaTime);
            cursorVisible = true;
            idleTime = 0.0f;
        }

        if (!stickMoved && !leftButton && !rightButton && wheelAxis == 0.0f) {
            idleTime += deltaTime;
            if (config.autoHide && idleTime >= AUTO_HIDE_SECONDS) { cursorVisible = false; }
        }
        else { idleTime = 0.0f; }

        lastSystemX = cursorX;
        lastSystemY = cursorY;
    }
    else {
        releaseButtons();
        lastSystemX = systemX;
        lastSystemY = systemY;
    }
}

void VirtualMouse::drawCursor(const VirtualMouseConfig& config) const {
    if (inputMode != InputMode::VirtualMouse) { return; }

    // Keep the OS cursor hidden even while auto-hide suppresses our larger,
    // high-contrast cursor. The backend reads this value on the next frame.
    ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    if (!cursorVisible) { return; }

    float radius = 7.0f * std::clamp(config.cursorSize, 0.6f, 2.0f);
    if (sentLeftButton || sentRightButton) { radius *= 1.25f; }
    ImVec2 position(cursorX, cursorY);
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    draw->AddCircleFilled(position, radius + 3.0f, IM_COL32(0, 0, 0, 230), 20);
    draw->AddCircleFilled(position, radius, sentLeftButton ? IM_COL32(255, 190, 40, 255) : IM_COL32(70, 220, 255, 255), 20);
    draw->AddCircle(position, radius, IM_COL32(255, 255, 255, 255), 20, 2.0f);
}

}
