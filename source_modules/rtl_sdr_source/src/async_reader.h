#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

// Thread around a blocking asynchronous read that is cancelled from outside
// (librtlsdr read_async / cancel_async). The cancel only works once the read is
// already running: earlier it returns an error and is forgotten. So a stop is
// remembered, and the cancel repeated until the read has really returned, with
// or without data callbacks.
class AsyncReader {
public:
    ~AsyncReader() {
        if (thread.joinable()) { thread.join(); }
    }

    template <class Prepare, class Read>
    void start(Prepare prepare, Read read) {
        stopRequested = false;
        done = false;
        endedAlone = false;
        thread = std::thread([this, prepare, read]() {
            prepare();
            if (!stopRequested) {
                read();
                if (!stopRequested) { endedAlone = true; }
            }
            {
                std::lock_guard<std::mutex> lock(mutex);
                done = true;
            }
            finished.notify_all();
        });
    }

    // The read returned without stop() asking: the device failed or went away.
    bool ended() const { return endedAlone; }

    // unblock() releases a callback stuck on the consumer, cancel() asks the
    // read to return. Returns once the thread has ended.
    template <class Unblock, class Cancel>
    void stop(Unblock unblock, Cancel cancel) {
        if (!thread.joinable()) { return; }
        stopRequested = true;
        unblock();
        std::unique_lock<std::mutex> lock(mutex);
        while (!done) {
            lock.unlock();
            cancel();
            lock.lock();
            finished.wait_for(lock, std::chrono::milliseconds(5), [this]() { return done; });
        }
        lock.unlock();
        thread.join();
    }

private:
    std::thread thread;
    std::atomic<bool> stopRequested{ false };
    std::atomic<bool> endedAlone{ false };
    std::mutex mutex;
    std::condition_variable finished;
    bool done = false;
};
