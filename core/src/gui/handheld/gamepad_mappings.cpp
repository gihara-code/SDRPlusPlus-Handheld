#include "gamepad_mappings.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace handheld {

namespace {

constexpr size_t GUID_LENGTH = 32;

bool isGuid(const std::string& text) {
    return text.size() == GUID_LENGTH &&
        std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isxdigit(c); });
}

// Lines of the form "<guid>,<name>,<element>:<binding>,..." for Linux or for
// every platform, without their line ending.
template <typename Callback>
void forEachMapping(const std::string& mappings, Callback callback) {
    std::istringstream stream(mappings);
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') { line.pop_back(); }
        size_t guidEnd = line.find(',');
        if (guidEnd == std::string::npos || !isGuid(line.substr(0, guidEnd))) { continue; }
        size_t nameEnd = line.find(',', guidEnd + 1);
        if (nameEnd == std::string::npos) { continue; }
        size_t platform = line.find("platform:");
        if (platform != std::string::npos && line.compare(platform, 14, "platform:Linux") != 0) { continue; }
        callback(line, line.substr(guidEnd + 1, nameEnd - guidEnd - 1));
    }
}

const char* const BUTTON_NAMES[] = {
    "a", "b", "x", "y", "leftshoulder", "rightshoulder", "back", "start",
    "guide", "leftstick", "rightstick", "dpup", "dpright", "dpdown", "dpleft"
};
const char* const AXIS_NAMES[] = { "leftx", "lefty", "rightx", "righty", "lefttrigger", "righttrigger" };

// "b3", "a2", "+a2", "-a2~", "h0.4".
bool parseInput(const std::string& text, GamepadMapping::Input& input) {
    size_t at = 0;
    input = GamepadMapping::Input();
    if (at < text.size() && (text[at] == '+' || text[at] == '-')) { input.half = text[at++] == '+' ? 1 : -1; }
    if (at >= text.size() || !std::strchr("abh", text[at])) { return false; }
    input.type = text[at++];
    const char* start = text.c_str() + at;
    char* end = nullptr;
    input.index = (int)std::strtol(start, &end, 10);
    if (end == start || input.index < 0) { return false; }
    if (input.type == 'h') {
        if (*end != '.') { return false; }
        start = end + 1;
        input.hatMask = (int)std::strtol(start, &end, 10);
        if (end == start) { return false; }
    }
    input.invert = *end == '~';
    return true;
}

float axisValue(const float* axes, int count, int index) {
    return index < count ? std::clamp(axes[index], -1.0f, 1.0f) : 0.0f;
}

// How far an input is "on", 0..1.
float amount(const GamepadMapping::Input& input, const float* axes, int axisCount,
    const unsigned char* buttons, int buttonCount, const unsigned char* hats, int hatCount) {
    switch (input.type) {
        case 'b': return input.index < buttonCount && buttons[input.index] ? 1.0f : 0.0f;
        case 'h': return input.index < hatCount && (hats[input.index] & input.hatMask) ? 1.0f : 0.0f;
        case 'a': {
            float value = axisValue(axes, axisCount, input.index) * (input.invert ? -1.0f : 1.0f);
            if (input.half > 0) { return std::max(0.0f, value); }
            if (input.half < 0) { return std::max(0.0f, -value); }
            return (value + 1.0f) * 0.5f;
        }
        default: return 0.0f;
    }
}

std::string lowercase(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return text;
}

}

std::string normalizeMappingGuids(const std::string& mappings) {
    std::string result;
    forEachMapping(mappings, [&](std::string line, const std::string&) {
        line.replace(4, 4, "0000");
        result += line;
        result += '\n';
    });
    return result;
}

std::string findMapping(const std::string& mappings, const std::string& name, const std::string& guid) {
    std::string wanted = guid.size() == GUID_LENGTH ? lowercase(guid.substr(0, 4) + "0000" + guid.substr(8)) : "";
    std::string byGuid;
    forEachMapping(mappings, [&](const std::string& line, const std::string&) {
        std::string lineGuid = lowercase(line.substr(0, GUID_LENGTH));
        lineGuid.replace(4, 4, "0000");
        if (!wanted.empty() && lineGuid == wanted) { byGuid = line; }
    });
    if (!byGuid.empty()) { return byGuid; }
    std::string byName = mappingForName(mappings, name, std::string(GUID_LENGTH, '0'));
    return byName.empty() ? "" : byName;
}

bool parseMapping(const std::string& line, GamepadMapping& mapping) {
    mapping = GamepadMapping();
    size_t guidEnd = line.find(',');
    size_t nameEnd = guidEnd == std::string::npos ? std::string::npos : line.find(',', guidEnd + 1);
    if (nameEnd == std::string::npos) { return false; }
    bool any = false;
    std::istringstream fields(line.substr(nameEnd + 1));
    std::string field;
    while (std::getline(fields, field, ',')) {
        size_t colon = field.find(':');
        if (colon == std::string::npos) { continue; }
        std::string key = field.substr(0, colon);
        std::string value = field.substr(colon + 1);
        if (key == "platform") {
            if (value != "Linux") { return false; }
            continue;
        }
        int output = 0;
        if (!key.empty() && (key[0] == '+' || key[0] == '-')) {
            output = key[0] == '+' ? 1 : -1;
            key.erase(0, 1);
        }
        GamepadMapping::Input input;
        if (!parseInput(value, input)) { continue; }
        for (size_t i = 0; i < mapping.buttons.size(); ++i) {
            if (!output && key == BUTTON_NAMES[i]) {
                mapping.buttons[i] = input;
                any = true;
            }
        }
        for (size_t i = 0; i < mapping.axes.size(); ++i) {
            if (key != AXIS_NAMES[i]) { continue; }
            GamepadMapping::Axis& axis = mapping.axes[i];
            (output > 0 ? axis.positive : output < 0 ? axis.negative : axis.full) = input;
            any = true;
        }
    }
    return any;
}

GamepadState applyMapping(const GamepadMapping& mapping, const float* axes, int axisCount,
    const unsigned char* buttons, int buttonCount, const unsigned char* hats, int hatCount) {
    GamepadState state;
    auto on = [&](const GamepadMapping::Input& input) {
        return amount(input, axes, axisCount, buttons, buttonCount, hats, hatCount);
    };
    for (size_t i = 0; i < mapping.buttons.size(); ++i) {
        const GamepadMapping::Input& input = mapping.buttons[i];
        // A full axis as a button counts from its middle, like a trigger.
        state.buttons[i] = input.type && on(input) > 0.5f ? 1 : 0;
    }
    for (size_t i = 0; i < mapping.axes.size(); ++i) {
        const GamepadMapping::Axis& axis = mapping.axes[i];
        float value = 0.0f;
        if (axis.full.type == 'a' && !axis.full.half) {
            value = axisValue(axes, axisCount, axis.full.index) * (axis.full.invert ? -1.0f : 1.0f);
        }
        else if (axis.full.type) {
            // A button, hat or half axis spans the whole output range.
            value = on(axis.full) * 2.0f - 1.0f;
        }
        else if (axis.positive.type || axis.negative.type) {
            value = (axis.positive.type ? on(axis.positive) : 0.0f) - (axis.negative.type ? on(axis.negative) : 0.0f);
        }
        else if (i >= 4) {
            value = -1.0f; // unmapped trigger: released
        }
        state.axes[i] = std::clamp(value, -1.0f, 1.0f);
    }
    return state;
}

std::string mappingForName(const std::string& mappings, const std::string& name, const std::string& guid) {
    if (!isGuid(guid) || name.empty()) { return ""; }
    std::string exact;
    std::string similar;
    forEachMapping(mappings, [&](const std::string& line, const std::string& mappingName) {
        std::string rewritten = guid + line.substr(GUID_LENGTH);
        if (mappingName == name) { exact = rewritten; }
        else if (lowercase(mappingName) == lowercase(name)) { similar = rewritten; }
    });
    return exact.empty() ? similar : exact;
}

}
