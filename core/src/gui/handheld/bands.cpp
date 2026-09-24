#include "bands.h"
#include <interfaces/radio.h>
#include <cmath>

namespace handheld {

namespace {

constexpr int NFM = RADIO_IFACE_MODE_NFM;
constexpr int WFM = RADIO_IFACE_MODE_WFM;
constexpr int AM = RADIO_IFACE_MODE_AM;
constexpr int USB = RADIO_IFACE_MODE_USB;
constexpr int LSB = RADIO_IFACE_MODE_LSB;
constexpr int CW = RADIO_IFACE_MODE_CW;

constexpr double kHz = 1e3;
constexpr double MHz = 1e6;

// Shortwave broadcast bands: AM, 5 kHz channels, 7 kHz filter.
Band shortwave(const char* meters, double minKHz, double maxKHz) {
    std::string label = std::string(meters) + " m";
    return { "Shortwave", label, "SW " + label, minKHz * kHz, maxKHz * kHz, minKHz * kHz,
        AM, 7000, 5000, 0, -1, false, true, true };
}

// Amateur SSB: lower sideband below 10 MHz, upper sideband above.
Band ssb(const char* meters, double minKHz, double maxKHz, double defaultKHz) {
    std::string label = std::string(meters) + " m";
    int mode = maxKHz < 10000.0 ? LSB : USB;
    return { "Ham SSB", label, "SSB " + label, minKHz * kHz, maxKHz * kHz, defaultKHz * kHz,
        mode, 2800, 100, 0, -1, false, true, maxKHz <= 30000.0 };
}

Band cw(const char* meters, double minKHz, double maxKHz, double defaultKHz) {
    std::string label = std::string(meters) + " m";
    return { "Ham CW", label, "CW " + label, minKHz * kHz, maxKHz * kHz, defaultKHz * kHz,
        CW, 500, 50, 0, -1, false, true, true };
}

}

const std::vector<Band>& bands() {
    static const std::vector<Band> list = {
        // FM broadcast including the extended band (eFM, 76-88 MHz) that
        // replaced AM stations. 200 kHz channels on odd tenths, 75 us.
        { "FM Broadcast", "76-108 MHz", "FM", 76.0 * MHz, 108.0 * MHz, 100.1 * MHz,
            WFM, 200000, 200000, 100000, 75, true, true, false },
        // Medium wave, 10 kHz channels in Region 2.
        { "AM (MW)", "530-1700 kHz", "AM", 530.0 * kHz, 1700.0 * kHz, 1000.0 * kHz,
            AM, 10000, 10000, 0, -1, false, true, true },

        shortwave("120", 2300, 2495),
        shortwave("90", 3200, 3400),
        shortwave("75", 3900, 4000),
        shortwave("60", 4750, 5060),
        shortwave("49", 5900, 6200),
        shortwave("41", 7200, 7450),
        shortwave("31", 9400, 9900),
        shortwave("25", 11600, 12100),
        shortwave("22", 13570, 13870),
        shortwave("19", 15100, 15800),
        shortwave("16", 17480, 17900),
        shortwave("15", 18900, 19020),
        shortwave("13", 21450, 21850),
        shortwave("11", 25670, 26100),

        ssb("160", 1800, 1850, 1840),
        ssb("80", 3500, 4000, 3750),
        ssb("40", 7000, 7300, 7150),
        ssb("20", 14000, 14350, 14200),
        ssb("17", 18068, 18168, 18130),
        ssb("15", 21000, 21450, 21300),
        ssb("10", 28000, 29700, 28500),

        cw("40", 7000, 7040, 7025),
        cw("20", 14000, 14070, 14030),

        // Civil aviation, AM on a 25 kHz raster (8.33 kHz is in the step list).
        { "Airband", "118-137 MHz", "AIR", 118.0 * MHz, 137.0 * MHz, 121.5 * MHz,
            AM, 8000, 25000, 0, -1, false, true, false },
        // Maritime VHF, channel 16 by default.
        { "Marine VHF", "156-162 MHz", "MARINE", 156.0 * MHz, 162.025 * MHz, 156.8 * MHz,
            NFM, 12500, 25000, 0, -1, false, true, false },
        { "Ham 2 m", "144-148 MHz", "2 m", 144.0 * MHz, 148.0 * MHz, 146.52 * MHz,
            NFM, 12500, 5000, 0, -1, false, true, false },
        { "Ham 70 cm", "430-440 MHz", "70 cm", 430.0 * MHz, 440.0 * MHz, 439.0 * MHz,
            NFM, 12500, 12500, 0, -1, false, true, false },
        // Citizens band (PX), AM on 26.965, 26.975 ... MHz.
        { "PX (CB)", "26.965-27.405 MHz", "PX", 26.965 * MHz, 27.405 * MHz, 27.065 * MHz,
            AM, 8000, 10000, 5000, -1, false, true, true },
    };
    return list;
}

double stepFrequency(double current, double step, double offset, int count) {
    if (step <= 0.0 || !count) { return current; }
    double position = (current - offset) / step;
    double base = count > 0 ? std::floor(position + 1e-6) : std::ceil(position - 1e-6);
    return (base + count) * step + offset;
}

int findBand(const std::string& shortName) {
    const auto& list = bands();
    for (int i = 0; i < (int)list.size(); ++i) {
        if (list[i].shortName == shortName) { return i; }
    }
    return -1;
}

}
