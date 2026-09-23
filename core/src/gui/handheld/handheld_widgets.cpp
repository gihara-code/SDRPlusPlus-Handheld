#include "handheld_widgets.h"

#include <imgui_internal.h>
#include <cstdio>

namespace handheld::widgets {

std::string formatFrequency(double frequency) {
    char text[64];
    if (frequency >= 1000000.0) {
        std::snprintf(text, sizeof(text), "%.6f MHz", frequency / 1000000.0);
    }
    else if (frequency >= 1000.0) {
        std::snprintf(text, sizeof(text), "%.3f kHz", frequency / 1000.0);
    }
    else {
        std::snprintf(text, sizeof(text), "%.0f Hz", frequency);
    }
    return text;
}

std::string formatBandwidth(double bandwidth) {
    char text[32];
    if (bandwidth >= 1000000.0) { std::snprintf(text, sizeof(text), "%.2f MHz", bandwidth / 1000000.0); }
    else if (bandwidth >= 1000.0) { std::snprintf(text, sizeof(text), "%.1f kHz", bandwidth / 1000.0); }
    else { std::snprintf(text, sizeof(text), "%.0f Hz", bandwidth); }
    return text;
}

void centeredText(const std::string& text) {
    float width = ImGui::CalcTextSize(text.c_str()).x;
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), (ImGui::GetWindowWidth() - width) * 0.5f));
    ImGui::TextUnformatted(text.c_str());
}

bool menuRow(const char* label, const std::string& value, bool selected, float height) {
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImVec2 avail = ImGui::GetContentRegionAvail();
    ImGui::PushID(label);
    // Focus is managed by ControllerInput. Keeping these mouse hit targets out
    // of ImGui navigation prevents A from activating both the logical row and
    // a different row under the virtual cursor.
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    bool clicked = ImGui::InvisibleButton("##handheld_row", ImVec2(avail.x, height));
    ImGui::PopItemFlag();
    bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();
    ImU32 background = ImGui::GetColorU32(selected ? ImGuiCol_HeaderActive : (hovered ? ImGuiCol_HeaderHovered : ImGuiCol_FrameBg));
    ImGui::GetWindowDrawList()->AddRectFilled(pos, ImVec2(pos.x + avail.x, pos.y + height), background, 7.0f);
    float textY = pos.y + (height - ImGui::GetTextLineHeight()) * 0.5f;
    ImGui::GetWindowDrawList()->AddText(ImVec2(pos.x + 18.0f, textY), ImGui::GetColorU32(ImGuiCol_Text), label);
    if (!value.empty()) {
        float valueWidth = ImGui::CalcTextSize(value.c_str()).x;
        ImGui::GetWindowDrawList()->AddText(ImVec2(pos.x + avail.x - valueWidth - 18.0f, textY), ImGui::GetColorU32(ImGuiCol_Text), value.c_str());
    }
    ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + height + 5.0f));
    return clicked;
}

void footer(const std::string& text, float height) {
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(pos, ImVec2(pos.x + ImGui::GetContentRegionAvail().x, pos.y + height), ImGui::GetColorU32(ImGuiCol_FrameBg), 5.0f);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (height - ImGui::GetTextLineHeight()) * 0.5f);
    centeredText(text);
}

}
