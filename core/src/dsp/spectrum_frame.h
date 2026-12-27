#pragma once

#include <cstdint>

namespace dsp {
    struct SpectrumFrame {
        int tuning = 0;
        double sampleRate = 0.0;
        uint64_t serial = 0;

        bool usable(int currentTuning, uint64_t consumed) const {
            return tuning > 0 && tuning == currentTuning && sampleRate > 0.0 && serial > consumed;
        }
    };
}
