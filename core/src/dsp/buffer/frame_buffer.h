#pragma once
#include "../block.h"
#include <atomic>
#include <functional>
#define TEST_BUFFER_SIZE 32

// IMPORTANT: THIS IS TRASH AND MUST BE REWRITTEN IN THE FUTURE

namespace dsp::buffer {
    template <class T>
    class SampleFrameBuffer : public block {
        using base_type = block;
    public:
        SampleFrameBuffer() {}

        SampleFrameBuffer(stream<T>* in) { init(in); }

        ~SampleFrameBuffer() {
            if (!base_type::_block_init) { return; }
            base_type::stop();
            for (int i = 0; i < TEST_BUFFER_SIZE; i++) {
                buffer::free(buffers[i]);
            }
        }

        void init(stream<T>* in) {
            _in = in;

            for (int i = 0; i < TEST_BUFFER_SIZE; i++) {
                buffers[i] = buffer::alloc<T>(STREAM_BUFFER_SIZE);
            }

            base_type::registerInput(in);
            base_type::registerOutput(&out);
            base_type::_block_init = true;
        }

        void setInput(stream<T>* in) {
            assert(base_type::_block_init);
            std::lock_guard<std::recursive_mutex> lck(base_type::ctrlMtx);
            base_type::tempStop();
            base_type::unregisterInput(_in);
            _in = in;
            base_type::registerInput(_in);
            base_type::tempStart();
        }

        void flush() {
            std::unique_lock lck(bufMtx);
            readCur = writeCur;
            queued = 0;
            gap = 0; // emptied on purpose: not a loss
        }

        int run() {
            // Wait for data
            int count = _in->read();
            if (count < 0) { return -1; }

            if (bypass) {
                memcpy(out.writeBuf, _in->readBuf, count * sizeof(T));
            out.writeFormat = _in->readFormat;
                _in->flush();
                if (!out.swap(count)) { return -1; }
                return count;
            }

            // Push it on the ring buffer
            {
                std::lock_guard<std::mutex> lck(bufMtx);
                // Full: the oldest block makes room, so what is heard stays recent
                // and the producer never waits.
                if (queued == TEST_BUFFER_SIZE) {
                    readCur = (readCur + 1) % TEST_BUFFER_SIZE;
                    queued--;
                    gap++;
                    droppedBlocks++;
                }
                memcpy(buffers[writeCur], _in->readBuf, count * sizeof(T));
                sizes[writeCur] = count;
                formats[writeCur] = _in->readFormat;
                writeCur = (writeCur + 1) % TEST_BUFFER_SIZE;
                queued++;
            }
            cnd.notify_all();
            _in->flush();
            return count;
        }

        void worker() {
            while (true) {
                // Wait for data
                std::unique_lock lck(bufMtx);
                cnd.wait(lck, [this]() { return queued > 0 || stopWorker; });
                if (stopWorker) { break; }

                // Write one to output buffer and unlock in preparation to swap buffers
                int count = sizes[readCur];
                memcpy(out.writeBuf, buffers[readCur], count * sizeof(T));
                int format = formats[readCur];
                readCur = (readCur + 1) % TEST_BUFFER_SIZE;
                queued--;
                uint64_t lost = gap;
                gap = 0;
                lck.unlock();

                // The block about to be handed over does not follow the last one.
                if (lost && onDiscontinuity) { onDiscontinuity(lost); }
                if constexpr (std::is_same_v<T, complex_t>) {
                    if (lost) { format = 0; }
                }
                out.writeFormat = format;

                // Swap
                if (!out.swap(count)) { break; }
            }
        }

        stream<T> out;

        int writeCur = 0;
        int readCur = 0;

        bool bypass = false;

        // Blocks overwritten because the consumer fell behind.
        std::atomic<uint64_t> droppedBlocks{ 0 };
        // Called on the reader thread, with the number of blocks lost, before the
        // first block after a gap is handed over. Set before start().
        std::function<void(uint64_t)> onDiscontinuity;

    private:
        void doStart() {
            base_type::workerThread = std::thread(&SampleFrameBuffer<T>::workerLoop, this);
            readWorkerThread = std::thread(&SampleFrameBuffer<T>::worker, this);
        }

        void doStop() {
            _in->stopReader();
            out.stopWriter();
            {
                // Same mutex as the wait predicate: no race, no lost wake-up.
                std::lock_guard<std::mutex> lck(bufMtx);
                stopWorker = true;
            }
            cnd.notify_all();

            if (base_type::workerThread.joinable()) { base_type::workerThread.join(); }
            if (readWorkerThread.joinable()) { readWorkerThread.join(); }

            _in->clearReadStop();
            out.clearWriteStop();
            stopWorker = false;
        }

        stream<T>* _in;

        std::thread readWorkerThread;
        std::mutex bufMtx;
        std::condition_variable cnd;
        T* buffers[TEST_BUFFER_SIZE];
        int sizes[TEST_BUFFER_SIZE];
        int formats[TEST_BUFFER_SIZE];

        bool stopWorker = false;
        int queued = 0;    // blocks in the ring
        uint64_t gap = 0;  // lost since the last block handed over
    };
}
