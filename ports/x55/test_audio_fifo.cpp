#include "../../sink_modules/audio_sink/src/jitter_fifo.h"

#include <cassert>
#include <cstdio>
#include <vector>

namespace {
std::vector<int> ramp(int from, int count) {
    std::vector<int> values(count);
    for (int i = 0; i < count; ++i) { values[i] = from + i; }
    return values;
}
}

int main() {
    JitterFifo<int> fifo;
    fifo.configure(100, 300);
    std::vector<int> out(40);

    // Silence until the target is queued, then the frames in order.
    fifo.push(ramp(1, 60).data(), 60);
    assert(fifo.pop(out.data(), 40) == 0 && out[0] == 0 && out[39] == 0);
    fifo.push(ramp(61, 60).data(), 60);
    assert(fifo.pop(out.data(), 40) == 40 && out[0] == 1 && out[39] == 40);
    // A late block is covered by what is queued: no gap.
    assert(fifo.pop(out.data(), 40) == 40 && out[0] == 41);
    assert(fifo.stats().underruns == 0 && fifo.stats().fill == 40);

    // Running dry plays what is left, then silence, and waits for the
    // target again.
    assert(fifo.pop(out.data(), 40) == 40 && out[39] == 120);
    assert(fifo.pop(out.data(), 40) == 0 && out[0] == 0);
    assert(fifo.stats().underruns == 1);
    fifo.push(ramp(121, 50).data(), 50);
    assert(fifo.pop(out.data(), 40) == 0);
    fifo.push(ramp(171, 50).data(), 50);
    assert(fifo.pop(out.data(), 40) == 40 && out[0] == 121);

    // Too much queued (fast dongle clock): the oldest frames are dropped down
    // to the target, and playback continues from the newest ones.
    fifo.push(ramp(1000, 250).data(), 250);
    JitterFifo<int>::Stats stats = fifo.stats();
    assert(stats.overflows == 1 && stats.fill == 250);
    assert(fifo.pop(out.data(), 40) == 40 && out[0] == 1000);

    // Wrap-around keeps the order.
    fifo.configure(10, 16);
    std::vector<int> small(6);
    for (int round = 0; round < 20; ++round) {
        fifo.push(ramp(round * 6, 6).data(), 6);
        if (round < 1) { continue; }
        assert(fifo.pop(small.data(), 6) == 6);
        assert(small[0] == (round - 1) * 6 && small[5] == (round - 1) * 6 + 5);
    }

    // A block larger than the FIFO keeps its newest part.
    fifo.configure(4, 8);
    fifo.push(ramp(0, 20).data(), 20);
    assert(fifo.stats().fill == 8);
    assert(fifo.pop(small.data(), 6) == 6 && small[0] == 12);

    std::puts("PASS: audio FIFO prefill, late blocks, underrun refill, overflow drop, wrap-around");
    return 0;
}
