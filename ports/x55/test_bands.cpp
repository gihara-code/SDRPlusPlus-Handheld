#include <gui/handheld/bands.h>
#include <interfaces/radio.h>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>

using handheld::Band;

namespace {
bool onGrid(double frequency, const Band& band) {
    double position = (frequency - band.gridOffsetHz) / band.stepHz;
    return std::abs(position - std::round(position)) < 1e-6;
}
}

int main() {
    const auto& list = handheld::bands();
    assert(list.size() == 30);

    std::set<std::string> names;
    std::set<std::string> closedGroups;
    std::string previousGroup;
    for (const Band& band : list) {
        // Unique names, and each group listed contiguously for the menu.
        assert(names.insert(band.shortName).second);
        if (band.group != previousGroup) {
            assert(!closedGroups.count(band.group));
            if (!previousGroup.empty()) { closedGroups.insert(previousGroup); }
            previousGroup = band.group;
        }
        assert(handheld::findBand(band.shortName) == (int)(&band - &list[0]));

        assert(band.minHz < band.maxHz);
        assert(band.contains(band.defaultHz));
        assert(band.stepHz > 0 && band.bandwidthHz > 0);
        assert(band.gridOffsetHz >= 0 && band.gridOffsetHz < band.stepHz);
        assert(onGrid(band.defaultHz, band));
        assert(band.hf == (band.maxHz <= 30e6));
        assert(band.mode >= 0 && band.mode < RADIO_IFACE_MODE_COUNT);
        // Amateur SSB convention: LSB below 10 MHz, USB above.
        if (band.mode == RADIO_IFACE_MODE_LSB) { assert(band.maxHz < 10e6); }
        if (band.mode == RADIO_IFACE_MODE_USB) { assert(band.minHz > 10e6); }
    }
    assert(handheld::findBand("missing") == -1);

    // Brazilian FM: odd tenths, 75 us, stereo.
    const Band& fm = list[handheld::findBand("FM")];
    assert(fm.minHz == 76e6 && fm.maxHz == 108e6);
    assert(fm.deemphasisUs == 75 && fm.stereo && fm.mode == RADIO_IFACE_MODE_WFM);
    assert(handheld::stepFrequency(88.1e6, fm.stepHz, fm.gridOffsetHz, 1) == 88.3e6);
    assert(handheld::stepFrequency(88.1e6, fm.stepHz, fm.gridOffsetHz, -1) == 87.9e6);
    assert(handheld::stepFrequency(88.1e6, fm.stepHz, fm.gridOffsetHz, 5) == 89.1e6);
    // From between channels the first step lands on the nearest channel.
    assert(handheld::stepFrequency(100.0e6, fm.stepHz, fm.gridOffsetHz, 1) == 100.1e6);
    assert(handheld::stepFrequency(100.0e6, fm.stepHz, fm.gridOffsetHz, -1) == 99.9e6);
    assert(std::abs(handheld::stepFrequency(100.05e6, fm.stepHz, fm.gridOffsetHz, 1) - 100.1e6) < 1e-3);

    // PX channels 26.965, 26.975 ...
    const Band& px = list[handheld::findBand("PX")];
    assert(std::abs(handheld::stepFrequency(26.965e6, px.stepHz, px.gridOffsetHz, 1) - 26.975e6) < 1e-3);

    // Plain rasters and degenerate input.
    assert(handheld::stepFrequency(7150037.0, 100.0, 0.0, 1) == 7150100.0);
    assert(handheld::stepFrequency(7150037.0, 100.0, 0.0, -1) == 7150000.0);
    assert(handheld::stepFrequency(1000.0, 0.0, 0.0, 1) == 1000.0);
    assert(handheld::stepFrequency(1000.0, 10.0, 0.0, 0) == 1000.0);

    std::puts("PASS: 30 bands on their channel grids, FM odd-tenth stepping");
    return 0;
}
