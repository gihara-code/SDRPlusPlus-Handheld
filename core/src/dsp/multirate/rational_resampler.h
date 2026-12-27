#pragma once
#include <vector>
#include <numeric>
#include "../processor.h"
#include "../filter/decimating_fir.h"
#include "../taps/from_array.h"
#include "polyphase_resampler.h"
#include "power_decimator.h"
#include "../taps/low_pass.h"
#include "../window/nuttall.h"

namespace dsp::multirate {
    template<class T>
    class RationalResampler : public Processor<T, T> {
        using base_type = Processor<T, T>;
    public:
        RationalResampler() {}

        RationalResampler(stream<T>* in, double inSamplerate, double outSamplerate) { init(in, inSamplerate, outSamplerate); }

        ~RationalResampler() {
            if (!base_type::_block_init) { return; }
            base_type::stop();
            taps::free(rtaps);
        }

        void init(stream<T>* in, double inSamplerate, double outSamplerate) {
            _inSamplerate = inSamplerate;
            _outSamplerate = outSamplerate;
            
            // Dummy initialization since only used for processing
            rtaps = taps::lowPass(0.25, 0.1, 1.0);
            decim.init(NULL, 2);
            resamp.init(NULL, 1, 1, rtaps);

            decim.out.free();
            resamp.out.free();

            // Proper configuration
            reconfigure();

            base_type::init(in);
        }

        // Passa-baixa que o chamador aplicaria na saida (0 = nenhum). Quando sai mais barato, o estagio
        // polifasico passa a fazer esse filtro tambem: ver hasChannelFilter().
        void setChannelFilter(double cutoff, double transWidth) {
            assert(base_type::_block_init);
            std::lock_guard<std::recursive_mutex> lck(base_type::ctrlMtx);
            if (cutoff == _chanCutoff && transWidth == _chanTrans) { return; }
            _chanCutoff = cutoff;
            _chanTrans = transWidth;
            if (mode != Mode::BOTH && mode != Mode::RESAMP_ONLY) { return; }

            // So os taps do polifasico mudam: decimador, historico e fase ficam como estao
            double bandwidth, width;
            bool merge = designPolyphase(bandwidth, width);
            if (!merge && !_chanMerged) { return; }
            base_type::tempStop();
            generatePolyphaseTaps(bandwidth, width);
            resamp.setTaps(rtaps);
            _chanMerged = merge;
            base_type::tempStart();
        }

        // true: a saida ja esta filtrada como pedido em setChannelFilter
        bool hasChannelFilter() const { return _chanMerged; }

        void reset() {
            assert(base_type::_block_init);
            std::lock_guard<std::recursive_mutex> lck(base_type::ctrlMtx);
            base_type::tempStop();
            decim.reset();
            resamp.reset();
            base_type::tempStart();
        }

        void setInSamplerate(double inSamplerate) {
            assert(base_type::_block_init);
            std::lock_guard<std::recursive_mutex> lck(base_type::ctrlMtx);
            base_type::tempStop();
            _inSamplerate = inSamplerate;
            reconfigure();
            base_type::tempStart();
        }

        void setOutSamplerate(double outSamplerate) {
            assert(base_type::_block_init);
            std::lock_guard<std::recursive_mutex> lck(base_type::ctrlMtx);
            base_type::tempStop();
            _outSamplerate = outSamplerate;
            reconfigure();
            base_type::tempStart();
        }

        void setRates(double inSamplerate, double outSamplerate) {
            assert(base_type::_block_init);
            std::lock_guard<std::recursive_mutex> lck(base_type::ctrlMtx);
            base_type::tempStop();
            _inSamplerate = inSamplerate;
            _outSamplerate = outSamplerate;
            reconfigure();
            base_type::tempStart();
        }

        inline int process(int count, const T* in, T* out) {
            switch(mode) {
                case Mode::BOTH:
                    count = decim.process(count, in, out);
                    return resamp.process(count, out, out);
                case Mode::DECIM_ONLY:
                    return decim.process(count, in, out);
                case Mode::RESAMP_ONLY:
                    return resamp.process(count, in, out);
                case Mode::NONE:
                    memcpy(out, in, count * sizeof(T));
                    return count;
            }
            return count;
        }

        int run() {
            int count = base_type::_in->read();
            if (count < 0) { return -1; }

            int outCount = process(count, base_type::_in->readBuf, base_type::out.writeBuf);

            // Swap if some data was generated
            base_type::_in->flush();
            if (outCount) {
                if (!base_type::out.swap(outCount)) { return -1; }
            }
            return outCount;
        }

    protected:
        enum Mode {
            BOTH,
            DECIM_ONLY,
            RESAMP_ONLY,
            NONE
        };

        void reconfigure() {
            _chanMerged = false;

            // No rates, nothing to compute.
            if (!std::isfinite(_inSamplerate) || !std::isfinite(_outSamplerate) || _inSamplerate <= 0 || _outSamplerate <= 0) {
                fprintf(stderr, "Warning: resampler rates %lf -> %lf ignored\n", _inSamplerate, _outSamplerate);
                mode = Mode::NONE;
                return;
            }

            // Highest power-of-two decimation for the power decimator, only when
            // there is something to decimate, and no further than it goes.
            int predecRatio = 1;
            if (_inSamplerate > _outSamplerate) {
                int maxPower = (int)log2((double)PowerDecimator<T>::getMaxRatio());
                int predecPower = std::min<int>(floor(log2(_inSamplerate / _outSamplerate)), maxPower);
                predecRatio = 1 << std::max(predecPower, 0);
            }
            double intSamplerate = _inSamplerate;

            // Configure the DDC
            bool useDecim = predecRatio > 1;
            if (useDecim) {
                intSamplerate = _inSamplerate / (double)predecRatio;
                decim.setRatio(predecRatio);
            }

            // Calculate interpolation and decimation for polyphase resampler
            int IntSR = round(intSamplerate);
            int OutSR = round(_outSamplerate);
            int gcd = std::gcd(IntSR, OutSR);
            int interp = OutSR / gcd;
            int decim = IntSR / gcd;

            // Check for excessive error
            double actualOutSR = (double)IntSR * (double)interp / (double)decim;
            double error = abs((actualOutSR - _outSamplerate) / _outSamplerate) * 100.0;
            if (error > 0.01) {
                fprintf(stderr, "Warning: resampling error is over 0.01%%: %lf\n", error);
            }
            
            // If the power decimator already did all the work, don't use the resampler
            if (interp == decim) {
                mode = useDecim ? Mode::DECIM_ONLY : Mode::NONE;
                return;
            }

            // Configure the polyphase resampler
            _interp = interp;
            _tapSamplerate = intSamplerate * (double)interp;
            double tapBandwidth, tapTransWidth;
            _chanMerged = designPolyphase(tapBandwidth, tapTransWidth);
            generatePolyphaseTaps(tapBandwidth, tapTransWidth);
            resamp.setRatio(interp, decim, rtaps);

            printf("[Resamp] predec: %d, interp: %d, decim: %d, inacc: %lf%%, taps: %d\n", predecRatio, interp, decim, error, rtaps.size);

            mode = useDecim ? Mode::BOTH : Mode::RESAMP_ONLY;
        }
        
        static constexpr int MAX_MERGED_TAPS = 65536;

        // Corte e transicao do estagio polifasico. true: inclui o filtro de canal
        bool designPolyphase(double& bandwidth, double& transWidth) {
            bandwidth = std::min<double>(_inSamplerate, _outSamplerate) / 2.0;
            transWidth = bandwidth * 0.1;

            // Um so filtro no lugar de polifasico + filtro de canal. So para saida larga (FM de radiodifusao), com
            // taxa intermediaria proxima da de saida: ali o filtro unico custa bem menos, qualquer que seja a
            // largura, e a decisao nao muda quando o usuario a ajusta. Nos modos estreitos o ganho seria nulo.
            if (_chanCutoff <= 0 || _outSamplerate < 200000.0) { return false; }
            // Interpolando, o polifasico precisa cortar em entrada/2 para rejeitar as imagens
            if (_inSamplerate < _outSamplerate) { return false; }
            if (_tapSamplerate / _interp > 1.25 * _outSamplerate) { return false; }
            if (_chanCutoff > _outSamplerate / 2.0 || taps::estimateTapCount(_chanTrans, _tapSamplerate) > MAX_MERGED_TAPS) { return false; }
            bandwidth = _chanCutoff;
            transWidth = _chanTrans;
            return true;
        }

        void generatePolyphaseTaps(double bandwidth, double transWidth) {
            taps::free(rtaps);
            rtaps = taps::lowPass(bandwidth, transWidth, _tapSamplerate);
            for (int i = 0; i < rtaps.size; i++) { rtaps.taps[i] *= (float)_interp; }
        }

        PowerDecimator<T> decim;
        PolyphaseResampler<T> resamp;
        tap<float> rtaps;
        double _inSamplerate;
        double _outSamplerate;
        Mode mode;
        double _chanCutoff = 0;
        double _chanTrans = 0;
        bool _chanMerged = false;
        int _interp = 1;
        double _tapSamplerate = 0;
    };
}