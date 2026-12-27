// DSP-04: 1000 start/stop cycles of the IQ buffer, with the consumer alternately
// active and idle, each under a timeout. Meant to run under ThreadSanitizer.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <future>

#include "dsp/buffer/frame_buffer.h"

using namespace std::chrono_literals;

static void stress() {
    dsp::stream<dsp::complex_t> in;
    dsp::buffer::SampleFrameBuffer<dsp::complex_t> buffer(&in);
    in.setBufferSize(64);
    for (int cycle = 0; cycle < 1000; ++cycle) {
        auto done = std::async(std::launch::async, [&]() {
            bool consume = cycle & 1;
            buffer.start();
            std::thread producer([&]() {
                for (int i = 0; i < 4; ++i) {
                    if (!in.swap(16)) { return; }
                }
            });
            std::thread consumer([&]() {
                while (consume && buffer.out.read() >= 0) { buffer.out.flush(); }
            });
            if (cycle % 4 >= 2) { std::this_thread::sleep_for(100us); }
            in.stopWriter();
            producer.join();
            buffer.stop();
            buffer.out.stopReader();
            consumer.join();
            buffer.out.clearReadStop();
            in.clearWriteStop();
        });
        if (done.wait_for(5s) != std::future_status::ready) {
            std::printf("FAIL: timeout in cycle %d\n", cycle);
            std::fflush(stdout);
            std::_Exit(1);
        }
    }
    std::printf("iq-buffer stop: ok (1000 cycles)\n");
}

// DSP-03: the consumer is paused (the buffer is not started) while numbered
// blocks arrive, then it catches up.
static void round(dsp::buffer::SampleFrameBuffer<dsp::complex_t>& buffer, dsp::stream<dsp::complex_t>& in,
    std::vector<uint64_t>& gaps, int sent, int& first) {
    uint64_t droppedBefore = buffer.droppedBlocks;
    gaps.clear();
    in.writeFormat = 17;
    for (int i = 0; i < sent; ++i) {
        in.writeBuf[0] = { (float)(first + i), 0.0f };
        assert(in.swap(1));
        assert(buffer.run() == 1);
    }
    int lost = std::max(sent - 32, 0);
    assert(buffer.droppedBlocks - droppedBefore == (uint64_t)lost);
    buffer.start();
    for (int i = lost; i < sent; ++i) {
        assert(buffer.out.read() == 1);
        assert(buffer.out.readBuf[0].re == (float)(first + i)); // oldest dropped, order kept
        assert(buffer.out.readFormat == (lost && i == lost ? 0 : 17));
        // The gap is announced before the first block after it, and only then.
        assert(gaps.size() == (lost ? 1u : 0u));
        buffer.out.flush();
    }
    buffer.stop();
    if (lost) { assert(gaps[0] == (uint64_t)lost); }
    assert(buffer.droppedBlocks - droppedBefore == (uint64_t)lost);
    first += sent;
}

static void overflow() {
    dsp::stream<dsp::complex_t> in;
    dsp::buffer::SampleFrameBuffer<dsp::complex_t> buffer(&in);
    in.setBufferSize(64);
    std::vector<uint64_t> gaps;
    buffer.onDiscontinuity = [&](uint64_t lost) { gaps.push_back(lost); };
    int first = 0;
    // Repeated: the later passes start after many turns of the ring.
    for (int pass = 0; pass < 8; ++pass) {
        for (int sent : { 31, 32, 33 }) { round(buffer, in, gaps, sent, first); }
    }
    round(buffer, in, gaps, 100, first);
    std::printf("iq-buffer overflow: ok\n");
}

int main() {
    overflow();
    stress();
    return 0;
}
