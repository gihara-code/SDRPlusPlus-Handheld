// DSP-05: an observer output that stops reading loses blocks, counted, while
// the other output still receives every block in order.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <future>

#include "dsp/routing/splitter.h"

using namespace std::chrono_literals;

int main() {
    dsp::stream<dsp::complex_t> in, spectrum, vfo;
    dsp::routing::Splitter<dsp::complex_t> splitter(&in);
    splitter.bindStream(&spectrum, true);
    splitter.bindStream(&vfo);
    splitter.start();

    const int blocks = 500;
    std::future<int> received = std::async(std::launch::async, [&]() {
        int expected = 0;
        while (expected < blocks && vfo.read() >= 0) {
            assert(vfo.readBuf[0].re == (float)expected);
            assert(vfo.readFormat == 17);
            expected++;
            vfo.flush();
        }
        return expected;
    });
    in.writeFormat = 17;
    for (int i = 0; i < blocks; ++i) {
        in.writeBuf[0] = { (float)i, 0.0f };
        assert(in.swap(1));
    }
    if (received.wait_for(5s) != std::future_status::ready) {
        std::printf("FAIL: reception held back by the observer\n");
        std::fflush(stdout);
        std::_Exit(1);
    }
    assert(received.get() == blocks);
    // The observer took the first block and then nothing.
    assert(spectrum.read() == 1 && spectrum.readBuf[0].re == 0.0f && spectrum.readFormat == 17);
    assert(splitter.droppedBlocks == blocks - 1);
    spectrum.flush();
    assert(in.swap(1));
    assert(spectrum.read() == 1 && spectrum.readFormat == 0);
    spectrum.flush();
    splitter.stop();
    splitter.unbindStream(&spectrum);
    std::printf("splitter: ok\n");
    return 0;
}
