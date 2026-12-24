#pragma once
#include <string.h>
#include "../processor.h"
#include "../taps/tap.h"

namespace dsp::filter {
    // FIR de entrada real e taps complexos, com saida complexa. Mesmo resultado de FIR<complex_t, complex_t>
    // com a parte imaginaria da entrada zerada, com metade das multiplicacoes.
    class RealComplexFIR : public Processor<float, complex_t> {
        using base_type = Processor<float, complex_t>;
    public:
        RealComplexFIR() {}

        RealComplexFIR(stream<float>* in, tap<complex_t>& taps) { init(in, taps); }

        ~RealComplexFIR() {
            if (!base_type::_block_init) { return; }
            base_type::stop();
            buffer::free(buffer);
        }

        void init(stream<float>* in, tap<complex_t>& taps) {
            _taps = taps;

            // Allocate and clear buffer
            buffer = buffer::alloc<float>(STREAM_BUFFER_SIZE + 64000);
            bufStart = &buffer[_taps.size - 1];
            buffer::clear<float>(buffer, _taps.size - 1);

            base_type::init(in);
        }

        void setTaps(tap<complex_t>& taps) {
            assert(base_type::_block_init);
            std::lock_guard<std::recursive_mutex> lck(base_type::ctrlMtx);
            base_type::tempStop();

            int oldTC = _taps.size;
            _taps = taps;

            // Update start of buffer
            bufStart = &buffer[_taps.size - 1];

            // Move existing data to make transition seemless
            if (_taps.size < oldTC) {
                memmove(buffer, &buffer[oldTC - _taps.size], (_taps.size - 1) * sizeof(float));
            }
            else if (_taps.size > oldTC) {
                memmove(&buffer[_taps.size - oldTC], buffer, (oldTC - 1) * sizeof(float));
                buffer::clear<float>(buffer, _taps.size - oldTC);
            }

            base_type::tempStart();
        }

        void reset() {
            assert(base_type::_block_init);
            std::lock_guard<std::recursive_mutex> lck(base_type::ctrlMtx);
            base_type::tempStop();
            buffer::clear<float>(buffer, _taps.size - 1);
            base_type::tempStart();
        }

        inline int process(int count, const float* in, complex_t* out) {
            // Copy data to work buffer
            memcpy(bufStart, in, count * sizeof(float));

            // Do convolution. The complex taps are VOLK's complex vector and the real data its float vector
            for (int i = 0; i < count; i++) {
                volk_32fc_32f_dot_prod_32fc((lv_32fc_t*)&out[i], (lv_32fc_t*)_taps.taps, &buffer[i], _taps.size);
            }

            // Move unused data
            memmove(buffer, &buffer[count], (_taps.size - 1) * sizeof(float));

            return count;
        }

        int run() {
            int count = base_type::_in->read();
            if (count < 0) { return -1; }

            process(count, base_type::_in->readBuf, base_type::out.writeBuf);

            base_type::_in->flush();
            if (!base_type::out.swap(count)) { return -1; }
            return count;
        }

    protected:
        tap<complex_t> _taps;
        float* buffer;
        float* bufStart;
    };
}
