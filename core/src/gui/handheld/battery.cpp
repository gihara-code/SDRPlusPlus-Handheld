#include "battery.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace {
    std::string readLine(const std::filesystem::path& path) {
        std::ifstream file(path);
        std::string line;
        std::getline(file, line);
        return line;
    }
}

namespace handheld {
    Battery readBattery(const std::string& root) {
        Battery battery;
        std::error_code error;
        int best = 0;
        for (std::filesystem::directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
            const std::filesystem::path& dir = it->path();
            // "Device" scope is the battery of a peripheral, such as a wireless pad.
            if (readLine(dir / "type") != "Battery" || readLine(dir / "scope") == "Device") { continue; }
            std::string capacity = readLine(dir / "capacity");
            char* parsed = nullptr;
            long percent = std::strtol(capacity.c_str(), &parsed, 10);
            if (parsed == capacity.c_str()) { continue; }
            // A system battery wins, then one named like a battery, then any.
            std::string name = dir.filename().string();
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return (char)std::tolower(c); });
            int rank = readLine(dir / "scope") == "System" ? 3 : (name.find("bat") != std::string::npos ? 2 : 1);
            if (rank <= best) { continue; }
            best = rank;
            std::string status = readLine(dir / "status");
            battery.present = true;
            battery.percent = (int)std::clamp(percent, 0L, 100L);
            battery.charging = status == "Charging";
            battery.discharging = status == "Discharging";
        }
        return battery;
    }
}
