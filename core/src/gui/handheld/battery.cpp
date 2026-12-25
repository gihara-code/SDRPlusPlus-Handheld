#include "battery.h"
#include <algorithm>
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
        for (std::filesystem::directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
            const std::filesystem::path& dir = it->path();
            // "Device" scope is the battery of a peripheral, such as a wireless pad.
            if (readLine(dir / "type") != "Battery" || readLine(dir / "scope") == "Device") { continue; }
            std::string capacity = readLine(dir / "capacity");
            if (capacity.empty()) { continue; }
            std::string status = readLine(dir / "status");
            battery.present = true;
            battery.percent = std::clamp(std::atoi(capacity.c_str()), 0, 100);
            battery.charging = status == "Charging";
            battery.discharging = status == "Discharging";
            break;
        }
        return battery;
    }
}
