#include "handheld_widgets.h"

#include <gui/style.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>

namespace handheld::widgets {

namespace {

// Picks the baked size that needs the least magnification.
TextStyle pickFont(ImFont* normal, ImFont* large, float size) {
    TextStyle style;
    style.size = size;
    style.font = normal;
    if (large && (!normal || size > normal->FontSize * 1.2f)) { style.font = large; }
    if (!style.font) { style.font = ImGui::GetFont(); }
    return style;
}

float ascent(const TextStyle& style) {
    return style.font->Ascent * (style.size / style.font->FontSize);
}

TextStyle scaled(TextStyle style, float factor) {
    style.size *= factor;
    return style;
}

}

float Layout::panelWidth() const {
    if (compact) { return display.x - px(20.0f); }
    return std::clamp(px(540.0f), display.x * 0.38f, display.x * 0.62f);
}

Layout makeLayout(float userScale) {
    Layout layout;
    layout.display = ImGui::GetIO().DisplaySize;
    // Below this width a side panel would hide most of the spectrum.
    constexpr float COMPACT_WIDTH = 960.0f;
    layout.compact = layout.display.x > 0.0f && layout.display.x < COMPACT_WIDTH;
    float displayScale = layout.compact
        ? std::max(0.5f, std::min(layout.display.y / 600.0f, layout.display.x / 800.0f))
        : std::max(0.5f, layout.display.y / 720.0f);
    layout.scale = displayScale * userScale;
    layout.small = pickFont(style::handheldFont, style::handheldFontLarge, layout.px(24.0f));
    layout.body = pickFont(style::handheldFont, style::handheldFontLarge, layout.px(26.0f));
    layout.title = pickFont(style::handheldFont, style::handheldFontLarge, layout.px(30.0f));
    layout.frequency = pickFont(style::handheldFrequencyFont, style::handheldFrequencyFontLarge, layout.px(72.0f));
    layout.spectrum = pickFont(style::handheldFont, style::handheldFontLarge, 24.0f * displayScale);
    return layout;
}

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

ImVec2 textSize(const TextStyle& style, const std::string& text) {
    return style.font->CalcTextSizeA(style.size, FLT_MAX, 0.0f, text.c_str());
}

void drawText(ImDrawList* draw, const TextStyle& style, ImVec2 pos, ImU32 color, const std::string& text, float clipRight) {
    if (clipRight > 0.0f) {
        ImVec4 clip(pos.x, pos.y, clipRight, pos.y + style.size * 1.5f);
        draw->AddText(style.font, style.size, pos, color, text.c_str(), nullptr, 0.0f, &clip);
    }
    else {
        draw->AddText(style.font, style.size, pos, color, text.c_str());
    }
}

void useTextStyle(const TextStyle& style) {
    // A child window's font size is also multiplied by its parent's scale.
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    float parentScale = window->ParentWindow ? window->ParentWindow->FontWindowScale : 1.0f;
    ImGui::SetWindowFontScale(style.size / (style.font->FontSize * parentScale));
}

void drawFrequency(ImDrawList* draw, const Layout& layout, ImVec2 min, ImVec2 max, double frequency) {
    long long hz = std::llround(std::max(0.0, frequency));
    char major[32];
    char minor[8];
    const char* unit;
    if (hz >= 1000000) {
        std::snprintf(major, sizeof(major), "%lld.%03lld", hz / 1000000, (hz / 1000) % 1000);
        unit = " MHz";
    }
    else {
        std::snprintf(major, sizeof(major), "%lld", hz / 1000);
        unit = " kHz";
    }
    std::snprintf(minor, sizeof(minor), ".%03lld", hz % 1000);

    TextStyle big = layout.frequency;
    TextStyle small = layout.title;
    float width = textSize(big, major).x + textSize(small, minor).x + textSize(small, unit).x;
    float available = max.x - min.x;
    if (width > available && width > 0.0f) {
        float factor = std::max(0.5f, available / width);
        big = scaled(big, factor);
        small = scaled(small, factor);
        width *= factor;
    }

    float x = min.x + std::max(0.0f, (available - width) * 0.5f);
    float y = min.y + ((max.y - min.y) - big.size) * 0.5f;
    float baseline = y + ascent(big);
    drawText(draw, big, ImVec2(x, y), COLOR_TEXT, major);
    x += textSize(big, major).x;
    drawText(draw, small, ImVec2(x, baseline - ascent(small)), COLOR_TEXT_DIM, minor);
    x += textSize(small, minor).x;
    drawText(draw, small, ImVec2(x, baseline - ascent(small)), COLOR_ACCENT, unit);
}

float drawChip(ImDrawList* draw, const Layout& layout, ImVec2 pos, float height, const std::string& text, ImU32 background, ImU32 foreground) {
    const TextStyle& style = layout.small;
    float padding = layout.px(12.0f);
    float width = textSize(style, text).x + padding * 2.0f;
    draw->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + height), background, layout.px(7.0f));
    drawText(draw, style, ImVec2(pos.x + padding, pos.y + (height - style.size) * 0.5f), foreground, text);
    return width;
}

RowAction menuRow(const Layout& layout, const std::string& label, const std::string& value,
    bool selected, bool adjustable, bool submenu, bool ensureVisible, bool* outOfView, bool allowHover) {
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x;
    float height = layout.rowHeight();
    ImVec2 max(pos.x + width, pos.y + height);

    // Focus is managed by ControllerInput. Keeping these mouse hit targets out
    // of ImGui navigation prevents A from activating a second row.
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    bool clicked = ImGui::InvisibleButton("##handheld_row", ImVec2(width, height));
    ImGui::PopItemFlag();
    bool hovered = allowHover && ImGui::IsItemHovered();

    if (outOfView) { *outOfView = false; }
    if (ensureVisible && selected) {
        float top = ImGui::GetWindowPos().y;
        float bottom = top + ImGui::GetWindowHeight();
        if (pos.y < top || max.y > bottom) {
            ImGui::SetScrollHereY(0.5f);
            if (outOfView) { *outOfView = true; }
        }
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    float rounding = layout.px(8.0f);
    draw->AddRectFilled(pos, max, selected ? COLOR_ROW_SELECTED : (hovered ? COLOR_ROW_HOVER : COLOR_ROW), rounding);
    if (selected) {
        draw->AddRectFilled(pos, ImVec2(pos.x + layout.px(5.0f), max.y), COLOR_ACCENT, rounding, ImDrawFlags_RoundCornersLeft);
    }

    const TextStyle& style = layout.body;
    float padding = layout.px(18.0f);
    float textY = pos.y + (height - style.size) * 0.5f;
    float arrow = layout.px(9.0f);
    float arrowGap = layout.px(10.0f);
    bool showArrows = adjustable && selected;

    float valueRight = max.x - padding;
    if (showArrows) { valueRight -= arrow + arrowGap; }
    if (submenu) {
        std::string chevron = ">";
        valueRight -= textSize(style, chevron).x;
        drawText(draw, style, ImVec2(valueRight, textY), COLOR_TEXT_DIM, chevron);
        valueRight -= layout.px(8.0f);
    }
    float valueWidth = value.empty() ? 0.0f : textSize(style, value).x;
    float valueX = valueRight - valueWidth;
    if (!value.empty()) {
        drawText(draw, style, ImVec2(valueX, textY), selected ? COLOR_TEXT : COLOR_ACCENT, value);
    }

    float centerY = pos.y + height * 0.5f;
    float leftArrowRight = valueX - arrowGap;
    float rightArrowLeft = valueRight + arrowGap;
    if (showArrows) {
        draw->AddTriangleFilled(ImVec2(leftArrowRight, centerY - arrow), ImVec2(leftArrowRight, centerY + arrow),
            ImVec2(leftArrowRight - arrow, centerY), COLOR_ACCENT);
        draw->AddTriangleFilled(ImVec2(rightArrowLeft, centerY - arrow), ImVec2(rightArrowLeft + arrow, centerY),
            ImVec2(rightArrowLeft, centerY + arrow), COLOR_ACCENT);
    }

    float labelClip = (showArrows ? leftArrowRight - arrow : valueX) - layout.px(14.0f);
    drawText(draw, style, ImVec2(pos.x + padding, textY), COLOR_TEXT, label, std::max(pos.x + padding, labelClip));

    ImGui::SetCursorScreenPos(ImVec2(pos.x, max.y + layout.px(6.0f)));

    if (!clicked) { return RowAction::None; }
    if (showArrows) {
        float mouseX = ImGui::GetIO().MousePos.x;
        if (mouseX <= leftArrowRight + arrowGap * 0.5f && mouseX >= leftArrowRight - arrow - arrowGap) { return RowAction::Decrease; }
        if (mouseX >= rightArrowLeft - arrowGap * 0.5f) { return RowAction::Increase; }
    }
    return RowAction::Activate;
}

void hintsBar(ImDrawList* draw, const Layout& layout, ImVec2 min, ImVec2 max, const std::vector<Hint>& hints) {
    draw->AddRectFilled(min, max, COLOR_BAR);
    draw->AddLine(min, ImVec2(max.x, min.y), IM_COL32(45, 55, 66, 255), std::max(1.0f, layout.px(1.0f)));

    const TextStyle& style = layout.small;
    float keyPadding = layout.px(8.0f);
    float innerGap = layout.px(8.0f);
    float hintGap = layout.px(28.0f);
    float available = (max.x - min.x) - layout.px(24.0f);

    std::vector<float> widths;
    float total = 0.0f;
    for (const Hint& hint : hints) {
        float width = textSize(style, hint.key).x + keyPadding * 2.0f + innerGap + textSize(style, hint.label).x;
        float next = total + (widths.empty() ? 0.0f : hintGap) + width;
        if (next > available) { break; }
        widths.push_back(width);
        total = next;
    }

    float x = min.x + ((max.x - min.x) - total) * 0.5f;
    float chipHeight = std::min(max.y - min.y - layout.px(8.0f), style.size + layout.px(8.0f));
    float chipY = min.y + ((max.y - min.y) - chipHeight) * 0.5f;
    float textY = min.y + ((max.y - min.y) - style.size) * 0.5f;
    for (size_t i = 0; i < widths.size(); ++i) {
        const Hint& hint = hints[i];
        float keyWidth = textSize(style, hint.key).x + keyPadding * 2.0f;
        draw->AddRect(ImVec2(x, chipY), ImVec2(x + keyWidth, chipY + chipHeight), COLOR_ACCENT, layout.px(6.0f), 0, std::max(1.0f, layout.px(1.5f)));
        drawText(draw, style, ImVec2(x + keyPadding, textY), COLOR_ACCENT, hint.key);
        drawText(draw, style, ImVec2(x + keyWidth + innerGap, textY), COLOR_TEXT, hint.label);
        x += widths[i] + hintGap;
    }
}


std::vector<Hint> panelHints(bool virtualMouse) {
    if (!virtualMouse) { return { { "DPAD", "MOVE / CHANGE" }, { "A", "SELECT" }, { "B", "BACK" }, { "START", "CLOSE" } }; }
    return { { "DPAD", "MOVE / CHANGE" }, { "A", "SELECT" }, { "B", "BACK" }, { "R2", "CLICK" }, { "START", "CLOSE" } };
}

}
