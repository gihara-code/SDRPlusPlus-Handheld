#pragma once

#include <imgui.h>
#include <string>
#include <vector>

namespace handheld::widgets {

constexpr ImU32 COLOR_ACCENT = IM_COL32(72, 217, 255, 255);
constexpr ImU32 COLOR_TEXT = IM_COL32(236, 241, 246, 255);
constexpr ImU32 COLOR_TEXT_DIM = IM_COL32(150, 161, 173, 255);
constexpr ImU32 COLOR_BAR = IM_COL32(20, 25, 31, 255);
constexpr ImU32 COLOR_PANEL = IM_COL32(15, 19, 25, 255);
constexpr ImU32 COLOR_ROW = IM_COL32(31, 37, 45, 255);
constexpr ImU32 COLOR_ROW_HOVER = IM_COL32(44, 55, 67, 255);
constexpr ImU32 COLOR_ROW_SELECTED = IM_COL32(26, 88, 116, 255);
constexpr ImU32 COLOR_GOOD = IM_COL32(96, 222, 128, 255);
constexpr ImU32 COLOR_WARN = IM_COL32(255, 192, 64, 255);
constexpr ImU32 COLOR_BAD = IM_COL32(255, 96, 96, 255);

struct TextStyle {
    ImFont* font = nullptr;
    float size = 16.0f;
};

// Every measurement of the handheld frontend derives from a single scale:
// 1.0 at 1280x720 with the UI scale setting at 100%.
// Narrow displays (under 960 px, e.g. 640x480) use the compact layout: the
// scale follows an 800x600 reference, so text stays legible on a small
// screen, and menus fill the screen instead of a side panel.
struct Layout {
    float scale = 1.0f;
    bool compact = false;
    ImVec2 display;
    TextStyle small;     // 24 px, the minimum text size
    TextStyle body;      // 26 px
    TextStyle title;     // 30 px
    TextStyle frequency; // 72 px
    // Spectrum labels ignore the UI scale: the waterfall's axis margins are fixed.
    TextStyle spectrum;  // 24 px

    float px(float value) const { return value * scale; }
    float topBarHeight() const { return px(48.0f); }
    float hintsHeight() const { return px(42.0f); }
    float rowHeight() const { return px(56.0f); }
    float panelWidth() const;
};

struct Hint {
    std::string key;
    std::string label;
};

enum class RowAction {
    None,
    Activate,
    Decrease,
    Increase
};

Layout makeLayout(float userScale);

std::string formatFrequency(double frequency);
std::string formatBandwidth(double bandwidth);

ImVec2 textSize(const TextStyle& style, const std::string& text);
// clipRight <= 0 disables clipping.
void drawText(ImDrawList* draw, const TextStyle& style, ImVec2 pos, ImU32 color, const std::string& text, float clipRight = 0.0f);
// Makes ImGui-drawn content of the current window (e.g. the waterfall) use this style.
void useTextStyle(const TextStyle& style);

// Radio-style readout: MHz.kHz large, Hz smaller, fitted into the box.
void drawFrequency(ImDrawList* draw, const Layout& layout, ImVec2 min, ImVec2 max, double frequency);
// Returns the chip width.
float drawChip(ImDrawList* draw, const Layout& layout, ImVec2 pos, float height, const std::string& text, ImU32 background, ImU32 foreground);

// A focusable menu row. Adjustable rows show arrows while selected; with a
// mouse, clicking an arrow decreases/increases instead of activating.
// When ensureVisible is set the row is scrolled into view; *outOfView reports
// whether it was still clipped this frame.
RowAction menuRow(const Layout& layout, const std::string& label, const std::string& value,
    bool selected, bool adjustable, bool submenu, bool ensureVisible, bool* outOfView, bool allowHover = true);

// Button hints, dropped from the end when they do not fit.
// The usual hints of a menu panel.
std::vector<Hint> panelHints(bool virtualMouse);
void hintsBar(ImDrawList* draw, const Layout& layout, ImVec2 min, ImVec2 max, const std::vector<Hint>& hints);

}
