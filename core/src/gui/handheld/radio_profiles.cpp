#include "radio_profiles.h"
#include <interfaces/radio.h>

namespace handheld {

const std::vector<RadioProfile>& radioProfiles() {
    static const std::vector<RadioProfile> profiles = {
        { "FM Broadcast", RADIO_IFACE_MODE_WFM, 100000, 180000, true },
        { "AM Broadcast", RADIO_IFACE_MODE_AM, 10000, 9000, true },
        { "Airband", RADIO_IFACE_MODE_AM, 25000, 10000, true },
        { "NFM", RADIO_IFACE_MODE_NFM, 12500, 12500, true },
        { "SSB", RADIO_IFACE_MODE_USB, 1000, 2400, true },
        { "CW", RADIO_IFACE_MODE_CW, 500, 800, true },
        { "Custom", RADIO_IFACE_MODE_WFM, 100000, 180000, true },
    };
    return profiles;
}

}
