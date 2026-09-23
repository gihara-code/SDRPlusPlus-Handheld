#include <cassert>
#include <chrono>
#include <dsp/stream.h>

int main() {
    dsp::stream<int> stream;

    auto start = std::chrono::steady_clock::now();
    assert(stream.tryRead() == 0);
    auto elapsed = std::chrono::steady_clock::now() - start;
    assert(elapsed < std::chrono::milliseconds(10));

    stream.writeBuf[0] = 17;
    stream.writeBuf[1] = 23;
    assert(stream.swap(2));
    assert(stream.tryRead() == 2);
    assert(stream.readBuf[0] == 17);
    assert(stream.readBuf[1] == 23);
    stream.flush();
    assert(stream.tryRead() == 0);

    stream.stopReader();
    assert(stream.tryRead() == -1);
    stream.clearReadStop();
    assert(stream.tryRead() == 0);
    return 0;
}
