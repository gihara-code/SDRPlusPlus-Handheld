#pragma once
#include <string>

namespace handheld {
    struct Battery {
        bool present = false;
        int percent = 0;
        bool charging = false;
        bool discharging = false;
    };

    // First system battery under a power_supply directory (Linux sysfs).
    // present is false where there is none, e.g. on other systems.
    Battery readBattery(const std::string& root);
}
