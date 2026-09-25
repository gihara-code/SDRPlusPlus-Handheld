#include "gamepad_mappings.h"

#include <algorithm>
#include <cctype>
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
