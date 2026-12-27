#pragma once

#include <cstring>
#include "../processor.h"

namespace dsp::buffer {
    // Assemble FFT input windows on the droppable spectrum branch. A tuning
    // change or a block marked unknown ends the previous window at that boundary.
    class SpectrumFramer : public Processor<complex_t, complex_t> {
    public:
        ~SpectrumFramer() {
            if (_block_init) { stop(); }
        }

        void init(stream<complex_t>* in, int keep, int skip) {
            this->keep = keep;
            this->skip = skip;
            Processor::init(in);
        }

        void configure(int keep, int skip) {
            std::lock_guard<std::recursive_mutex> lock(ctrlMtx);
            tempStop();
            this->keep = keep;
            this->skip = skip;
            reset();
            tempStart();
        }

        int run() override {
            int count = _in->read();
            if (count < 0) { return -1; }
            int tuning = _in->readFormat;
            if (tuning != frameTuning) {
                reset();
                frameTuning = tuning;
            }

            for (int position = 0; position < count;) {
                int omitted = std::min(remainingSkip, count - position);
                position += omitted;
                remainingSkip -= omitted;
                int length = std::min(keep - filled, count - position);
                std::memcpy(out.writeBuf + filled, _in->readBuf + position, length * sizeof(complex_t));
                position += length;
                filled += length;
                if (filled != keep) { continue; }

                filled = 0;
                remainingSkip = skip;
                out.writeFormat = frameTuning;
                if (!out.swap(keep)) {
                    _in->flush();
                    return -1;
                }
            }
            _in->flush();
            return count;
        }

    protected:
        void doStop() override {
            Processor::doStop();
            reset();
        }

    private:
        void reset() {
            filled = 0;
            remainingSkip = 0;
            frameTuning = 0;
        }

        int keep = 0;
        int skip = 0;
        int filled = 0;
        int remainingSkip = 0;
        int frameTuning = 0;
    };
}
