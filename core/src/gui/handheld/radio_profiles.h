#pragma once

#include <string>
#include <vector>

namespace handheld {

struct RadioProfile {
    std::string name;
    int mode;
    int stepHz;
    int bandwidthHz;
    bool tunerAgc;
};

const std::vector<RadioProfile>& radioProfiles();

}
