// RTL-01: stop of the RTL-SDR reader against a simulated driver that behaves
// like librtlsdr 2.0.3 (cancel before the read is running returns -2 and is
// lost). Barriers hold the worker at each point while stop() is called.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <functional>
#include <future>

#include "../../source_modules/rtl_sdr_source/src/async_reader.h"
#include "../../source_modules/rtl_sdr_source/src/capture_tag.h"
#include "../../source_modules/rtl_sdr_source/src/gain.h"

using namespace std::chrono_literals;

struct Driver {
    std::atomic<int> status{ 0 }; // 0 inactive, 1 running, 2 canceling
    std::atomic<int> closed{ 0 }, lost{ 0 };
    int cancel() {
        int running = 1;
        if (status.compare_exchange_strong(running, 2)) { return 0; }
        ++lost;
        return -2;
    }
};

enum Point { BEFORE_RESET, BEFORE_RUNNING, READING, AFTER_READ };

static void run(Point point, bool callbacks) {
    Driver driver;
    std::promise<void> reached, release;
    std::shared_future<void> released = release.get_future().share();
    std::atomic<bool> unblocked{ false };
    std::atomic<bool> ended{ false };
    auto hold = [&](Point here) {
        if (here != point) { return; }
        reached.set_value();
        if (here == READING) { return; }
        released.wait();
    };
    AsyncReader reader;
    reader.start(
        [&]() { hold(BEFORE_RESET); },
        [&]() {
            hold(BEFORE_RUNNING);
            driver.status = 1;
            hold(READING);
            while (driver.status == 1) {
                // A callback stuck on the consumer until the stream is stopped.
                if (callbacks) { while (!unblocked && driver.status == 1) { std::this_thread::sleep_for(1ms); } }
                std::this_thread::sleep_for(1ms);
            }
            driver.status = 0;
            hold(AFTER_READ);
            ended = true;
        });
    // AFTER_READ: something else ends the read first (device error).
    if (point == AFTER_READ) {
        while (driver.cancel() != 0) { std::this_thread::sleep_for(1ms); }
    }
    assert(reached.get_future().wait_for(1s) == std::future_status::ready);

    auto before = std::chrono::steady_clock::now();
    std::promise<void> stopping;
    std::thread stopper([&]() {
        reader.stop([&]() { unblocked = true; stopping.set_value(); }, [&]() { driver.cancel(); });
        ++driver.closed; // the module closes the handle here, after the join
    });
    stopping.get_future().wait();
    std::this_thread::sleep_for(20ms); // cancels attempted while held
    release.set_value();
    stopper.join();
    auto took = std::chrono::steady_clock::now() - before;
    assert(took < 1s);
    assert(driver.closed == 1);
    assert(driver.status == 0);
    // Stopped before reading: the read is skipped or cancelled, never left running.
    if (point == READING || point == AFTER_READ) { assert(ended); }
    reader.stop([]() {}, []() { assert(false); }); // second stop does nothing
}

// RTL-02: a read that returns without being asked to is reported; a stop is not.
static void spontaneousEnd() {
    for (bool alone : { true, false }) {
        AsyncReader reader;
        std::atomic<bool> cancel{ false };
        assert(!reader.ended());
        reader.start([]() {}, [&]() {
            while (!alone && !cancel) { std::this_thread::sleep_for(1ms); }
        });
        if (alone) {
            for (int i = 0; !reader.ended(); ++i) {
                assert(i < 1000);
                std::this_thread::sleep_for(1ms);
            }
        }
        else { assert(!reader.ended()); }
        reader.stop([]() {}, [&]() { cancel = true; });
        assert(reader.ended() == alone);
    }
}

// RTL-03: the same saved index on two tuners, and on none.
static void gainIndex() {
    assert(clampGainIndex(20, 29) == 20); // R828D
    assert(clampGainIndex(20, 5) == 4);   // FC0013
    assert(clampGainIndex(-1, 29) == 0);
    assert(clampGainIndex(20, 0) == 0);
}

// Retuning without stopping the read: nothing filled before the tuner moved may
// carry the new tuning.
static void captureTag() {
    CaptureTag tag;
    tag.reset(3);
    assert(tag.next() == 3);
    tag.moving();
    for (int i = 0; i < 5; ++i) { assert(tag.next() == 0); } // during the move
    tag.moved(4);
    for (int i = 0; i < CaptureTag::STALE; ++i) { assert(tag.next() == 0); }
    assert(tag.next() == 4 && tag.next() == 4);
    static_assert(CaptureTag::STALE > CaptureTag::BUFFERS, "every queued buffer is skipped");
    // Another retune before the skip ends starts it over.
    tag.moved(5);
    assert(tag.next() == 0);
    tag.moved(6);
    for (int i = 0; i < CaptureTag::STALE; ++i) { assert(tag.next() == 0); }
    assert(tag.next() == 6);
}

// A refused frequency leaves the tuner where it was and its samples unknown.
static void refusedFrequency() {
    CaptureTag tag;
    tag.reset(1);
    uint32_t tuner = 100000000, good = 100000000;
    auto set = [&](uint32_t hz) {
        if (hz < 500000 || hz > 1700000000) { return false; }
        tuner = hz;
        return true;
    };
    assert(!retuneCapture(tag, 2, 100000, good, set));
    assert(tuner == 100000000 && good == 100000000);
    for (int i = 0; i <= CaptureTag::STALE; ++i) { assert(tag.next() == 0); }
    assert(retuneCapture(tag, 3, 7100000, good, set) && tuner == 7100000 && good == 7100000);
    for (int i = 0; i < CaptureTag::STALE; ++i) { assert(tag.next() == 0); }
    assert(tag.next() == 3);
}

int main() {
    refusedFrequency();
    captureTag();
    spontaneousEnd();
    gainIndex();
    for (int i = 0; i < 20; ++i) {
        for (Point point : { BEFORE_RESET, BEFORE_RUNNING, READING, AFTER_READ }) {
            for (bool callbacks : { true, false }) { run(point, callbacks); }
        }
    }
    std::printf("async-reader: ok (160 cases)\n");
    return 0;
}
