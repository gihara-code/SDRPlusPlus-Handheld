#pragma once

#include <imgui.h>
#include <string>

namespace handheld::widgets {

std::string formatFrequency(double frequency);
std::string formatBandwidth(double bandwidth);
void centeredText(const std::string& text);
bool menuRow(const char* label, const std::string& value, bool selected, float height);
void footer(const std::string& text, float height);

}
