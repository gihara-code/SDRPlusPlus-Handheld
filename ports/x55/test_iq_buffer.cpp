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

int main() {
    stress();
    return 0;
}
