#pragma once
#include <algorithm>
#include <vector>

// The scanner's threshold is meant for a line about as coarse as the screen:
// the highest of each group of FFT bins. Given every raw bin, the strongest of
// a channel stands 10 dB above the floor on noise alone.
constexpr int SCAN_POINTS = 1024; // across the whole sample rate

// Bins first..last of a frame of rawSize, reduced by maximum in groups counted
// from bin 0 of the frame. Returns the group size; firstBin is where the first
// group starts. points <= 0 keeps every bin.
inline int poolScanBins(const float* raw, int rawSize, int first, int last, int points, std::vector<float>& bins,
    int& firstBin) {
    int group = points > 0 ? std::max(1, rawSize / points) : 1;
    firstBin = first / group * group;
    bins.clear();
    for (int at = firstBin; at <= last; at += group) {
        float best = raw[at];
        for (int i = at + 1; i < std::min(at + group, rawSize); ++i) { best = std::max(best, raw[i]); }
        bins.push_back(best);
    }
    return group;
}
