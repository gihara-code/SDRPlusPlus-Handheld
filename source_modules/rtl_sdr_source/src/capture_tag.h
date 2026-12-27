#pragma once
#include <cstdint>
#include <mutex>

// Which tuning the samples of each USB buffer belong to, without stopping the
// read to retune (that interrupts the audio). Buffers already submitted or
// filled when the tuner moves still hold the old frequency: they are reported
// as 0, unknown, and so are those arriving while it moves.
class CaptureTag {
public:
    // librtlsdr's transfer buffers, and a margin for the dongle's own queue.
    static constexpr int BUFFERS = 15;
    static constexpr int STALE = BUFFERS + 4;

    // A new read: nothing old is on the way.
    void reset(int id) { set(id, 0); }
    // Before moving the tuner, and after it has moved.
    void moving() { set(0, 0); }
    void moved(int id) { set(id, STALE); }

    // Reader thread, once per buffer.
    int next() {
        std::lock_guard<std::mutex> lock(mutex);
        if (stale > 0) {
            --stale;
            return 0;
        }
        return current;
    }

private:
    void set(int id, int skip) {
        std::lock_guard<std::mutex> lock(mutex);
        current = id;
        stale = skip;
    }

    std::mutex mutex;
    int current = 0;
    int stale = 0;
};

// Retunes while the read goes on. set(hz) moves the tuner and says whether it
// took. A refused frequency puts the tuner back on the last good one (0: none),
// so reception carries on; its buffers stay unknown, as they are not what was
// asked for.
template <class Set> bool retuneCapture(CaptureTag& tag, int capture, uint32_t target, uint32_t& good, Set set) {
    tag.moving();
    if (set(target)) {
        good = target;
        tag.moved(capture);
        return true;
    }
    if (good) { set(good); }
    return false;
}
