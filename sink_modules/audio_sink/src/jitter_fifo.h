#pragma once

#include <algorithm>
#include <cstddef>
#include <mutex>
#include <vector>

// Audio FIFO between the DSP and the sound card callback. The DSP delivers
// blocks with some jitter (more on slow handhelds); the callback plays from
// the FIFO and only starts, or restarts after running dry, once `target`
// frames are queued. Beyond `capacity` the oldest frames are dropped down to
// the target, which bounds the latency when the dongle's clock runs faster
// than the sound card's.
template <class T>
class JitterFifo {
public:
    struct Stats {
        size_t underruns = 0;
        size_t overflows = 0;
        size_t fill = 0;
    };

    void configure(size_t target, size_t capacity) {
        std::lock_guard<std::mutex> lck(mtx);
        _target = std::max<size_t>(1, target);
        buffer.assign(std::max(capacity, _target + 1), T{});
        head = 0;
        size = 0;
        playing = false;
    }

    void clear() {
        std::lock_guard<std::mutex> lck(mtx);
        head = 0;
        size = 0;
        playing = false;
    }

    void push(const T* data, size_t count) {
        std::lock_guard<std::mutex> lck(mtx);
        size_t capacity = buffer.size();
        if (!capacity) { return; }
        if (count > capacity) {
            data += count - capacity;
            count = capacity;
        }
        if (size + count > capacity) {
            size_t drop = std::min(size, size + count - std::min(_target, capacity - count));
            head = (head + drop) % capacity;
            size -= drop;
            overflows++;
        }
        size_t tail = (head + size) % capacity;
        size_t first = std::min(count, capacity - tail);
        std::copy(data, data + first, buffer.begin() + tail);
        std::copy(data + first, data + count, buffer.begin());
        size += count;
    }

    // Always fills `count` frames; silence where nothing can be played.
    // Returns the number of frames that came from the FIFO.
    size_t pop(T* out, size_t count) {
        std::lock_guard<std::mutex> lck(mtx);
        if (!playing && size >= _target) { playing = true; }
        size_t taken = 0;
        if (playing) {
            size_t capacity = buffer.size();
            taken = std::min(count, size);
            size_t first = std::min(taken, capacity - head);
            std::copy(buffer.begin() + head, buffer.begin() + head + first, out);
            std::copy(buffer.begin(), buffer.begin() + (taken - first), out + first);
            head = (head + taken) % capacity;
            size -= taken;
            if (taken < count) {
                // Ran dry: refill to the target before playing again.
                playing = false;
                underruns++;
            }
        }
        std::fill(out + taken, out + count, T{});
        return taken;
    }

    Stats stats() {
        std::lock_guard<std::mutex> lck(mtx);
        return { underruns, overflows, size };
    }

private:
    std::mutex mtx;
    std::vector<T> buffer;
    size_t _target = 1;
    size_t head = 0;
    size_t size = 0;
    bool playing = false;
    size_t underruns = 0;
    size_t overflows = 0;
};
