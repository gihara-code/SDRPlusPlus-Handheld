#pragma once

#include <string>
#include <vector>

namespace handheld {

// A listening band with receiver settings tuned for it. Frequencies follow
// the Brazilian allocations (ITU Region 2).
struct Band {
    std::string group;     // row in the Bands menu, e.g. "Shortwave"
    std::string label;     // choice inside the group, e.g. "49 m"
    std::string shortName; // used in chips and memory names, e.g. "SW 49 m"
    double minHz;
    double maxHz;
    double defaultHz;
    int mode;              // RADIO_IFACE_MODE_*
    int bandwidthHz;
    int stepHz;
    // Channels sit at offset + n * step (e.g. FM: 88.1, 88.3 MHz ...).
    int gridOffsetHz;
    // De-emphasis in microseconds, -1 leaves the demodulator setting alone.
    int deemphasisUs;
    bool stereo;
    bool tunerAgc;
    // Below 30 MHz. The RTL-SDR Blog V4 receives it natively; generic
    // dongles need direct sampling (Q branch).
    bool hf;

    bool contains(double frequency) const { return frequency >= minHz && frequency <= maxHz; }
};

const std::vector<Band>& bands();
// -1 when no band has that short name.
int findBand(const std::string& shortName);

// Frequency `count` channels away on the raster offset + n * step. From a
// frequency between channels, the first step lands on the nearest channel in
// the direction of travel instead of skipping it.
double stepFrequency(double current, double step, double offset, int count);

}
