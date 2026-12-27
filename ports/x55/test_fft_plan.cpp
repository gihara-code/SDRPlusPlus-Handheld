// DSP-02: replanning many times leaves the live heap where it was.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <malloc.h>

#include "signal_path/fft_plan.h"

static size_t liveBytes() {
    struct mallinfo info = mallinfo();
    return (size_t)info.uordblks + (size_t)info.hblkhd;
}

int main() {
    FFTPlan fft;
    const int sizes[] = { 1024, 8192, 2048, 65536, 4096 };
    for (int i = 0; i < 10; ++i) {
        for (int size : sizes) { assert(fft.resize(size) && fft.size() == size); }
    }
    fftwf_plan same = fft.plan;
    assert(fft.resize(fft.size()) && fft.plan == same); // no replanning
    size_t before = liveBytes();
    for (int i = 0; i < 200; ++i) {
        for (int size : sizes) { assert(fft.resize(size)); }
    }
    long growth = (long)liveBytes() - (long)before;
    std::printf("fft-plan: ok (heap growth over 1000 replans: %ld bytes)\n", growth);
    assert(growth < 64 * 1024);
    return 0;
}
