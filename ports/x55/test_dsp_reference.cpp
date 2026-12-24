// Testes numericos de referencia do DSP do caminho de FM estereo: as classes reais de core/src/dsp
// contra uma referencia escalar em dupla precisao calculada aqui mesmo. Entrada com semente fixa,
// entregue em blocos irregulares para pegar erro de estado entre chamadas.
// Os limites sao cerca de 2x o erro medido (VOLK NEON, arm64 sob qemu).
#include <algorithm>
#include <complex>
#include <math.h>
#include <random>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

#include <dsp/channel/rx_vfo.h>
#include <dsp/demod/broadcast_fm.h>
#include <dsp/demod/quadrature.h>
#include <dsp/filter/fir.h>
#include <dsp/filter/decimating_fir.h>
#include <dsp/filter/real_complex_fir.h>
#include <dsp/multirate/rational_resampler.h>
#include <dsp/taps/band_pass.h>
#include <dsp/taps/low_pass.h>

using dsp::complex_t;
using dsp::stereo_t;
typedef std::complex<double> cd;

static const double PI = 3.14159265358979323846;
static int failures = 0;

static cd wide(float v) { return cd(v, 0.0); }
static cd wide(complex_t v) { return cd(v.re, v.im); }
static cd wide(stereo_t v) { return cd(v.l, v.r); }

template <class T>
static std::vector<cd> wide(const T* v, int count) {
    std::vector<cd> out(count);
    for (int i = 0; i < count; i++) { out[i] = wide(v[i]); }
    return out;
}

// Ruido uniforme em [-1, 1) em cada componente
template <class T>
static std::vector<T> noise(int count, unsigned int seed) {
    std::mt19937 rng(seed);
    std::vector<T> out(count);
    float* f = (float*)out.data();
    for (size_t i = 0; i < count * (sizeof(T) / sizeof(float)); i++) {
        f[i] = (float)(rng() * (2.0 / 4294967296.0) - 1.0);
    }
    return out;
}

// Chama process em blocos de tamanhos irregulares e junta a saida
template <class I, class O, class F>
static std::vector<O> inBlocks(std::vector<I>& in, F process) {
    static const int sizes[] = { 1, 2, 3, 997, 5, 4096, 64, 1, 13, 2048, 317, 7, 8191, 31 };
    std::vector<O> out;
    std::vector<O> block(16384);
    int pos = 0;
    for (int i = 0; pos < (int)in.size(); i++) {
        int count = std::min<int>(sizes[i % (sizeof(sizes) / sizeof(int))], in.size() - pos);
        int n = process(count, &in[pos], block.data());
        out.insert(out.end(), block.begin(), block.begin() + n);
        pos += count;
    }
    return out;
}

static void report(const std::string& name, double maxErr, double sumSq, size_t n, size_t expected, double limMax, double limRms) {
    double rms = n ? sqrt(sumSq / (double)n) : 0.0;
    bool ok = n && n == expected && maxErr <= limMax && rms <= limRms;
    printf("%-4s %-34s max=%.3e (lim %.1e) rms=%.3e (lim %.1e) n=%zu/%zu\n",
           ok ? "ok" : "FAIL", name.c_str(), maxErr, limMax, rms, limRms, n, expected);
    if (!ok) { failures++; }
}

// Erro por componente (parte real/imaginaria ou canal L/R)
template <class T>
static void compare(const std::string& name, const std::vector<T>& out, const std::vector<cd>& ref, double limMax, double limRms) {
    const bool real = std::is_same_v<T, float>;
    double maxErr = 0.0, sumSq = 0.0;
    size_t n = std::min(out.size(), ref.size());
    for (size_t i = 0; i < n; i++) {
        cd e = wide(out[i]) - ref[i];
        maxErr = std::max({ maxErr, fabs(e.real()), fabs(e.imag()) });
        sumSq += real ? std::norm(e) : std::norm(e) / 2.0;
    }
    // Uma saida NaN nao pode passar despercebida pelo std::max
    if (std::isnan(sumSq)) { maxErr = sumSq; }
    report(name, maxErr, sumSq, out.size(), ref.size(), limMax, limRms);
}

// ---- Referencias ----

// y[i] = soma_j x[i*decim - (N-1) + j] * h[j], com zeros antes do inicio
static std::vector<cd> refFir(const std::vector<cd>& x, const std::vector<cd>& h, int decim = 1) {
    std::vector<cd> y;
    int N = h.size();
    for (int i = 0; i < (int)x.size(); i += decim) {
        cd acc = 0.0;
        for (int j = std::max(0, N - 1 - i); j < N; j++) { acc += x[i - (N - 1) + j] * h[j]; }
        y.push_back(acc);
    }
    return y;
}

// Reamostragem L/M: y[m] = soma_n x[n] * g[m*M - n*L], g = h completado com zeros ate um multiplo de L e invertido
static std::vector<cd> refResample(const std::vector<cd>& x, const std::vector<double>& h, long long L, long long M) {
    long long len = ((h.size() + L - 1) / L) * L;
    std::vector<cd> y;
    for (long long t = 0; t / L < (long long)x.size(); t += M) {
        cd acc = 0.0;
        for (long long n = t / L; n >= 0 && t - n * L < len; n--) {
            long long i = len - 1 - (t - n * L);
            if (i < (long long)h.size()) { acc += x[n] * h[i]; }
        }
        y.push_back(acc);
    }
    return y;
}

// Sinc janelado (Nuttall) em dupla precisao, mesma definicao de dsp::taps
static std::vector<double> refSinc(int count, double cutoff, double samplerate) {
    double omega = 2.0 * PI * cutoff / samplerate;
    std::vector<double> h(count);
    for (int i = 0; i < count; i++) {
        double t = (double)i - (double)count / 2.0 + 0.5;
        double a = 2.0 * PI * ((double)i + 0.5) / (double)count;
        double win = 0.355768 - 0.487396 * cos(a) + 0.144232 * cos(2.0 * a) - 0.012604 * cos(3.0 * a);
        h[i] = (t == 0.0 ? 1.0 : sin(t * omega) / (t * omega)) * win * omega / PI;
    }
    return h;
}

static std::vector<double> refLowPass(double cutoff, double transWidth, double samplerate) {
    return refSinc((int)(3.8 * samplerate / transWidth), cutoff, samplerate);
}

// ---- Casos ----

template <class D, class T>
static void testFir(const std::string& name, dsp::tap<T>& taps, unsigned int seed, double limMax, double limRms) {
    std::vector<D> in = noise<D>(40000, seed);
    dsp::filter::FIR<D, T> fir;
    fir.init(NULL, taps);
    auto out = inBlocks<D, D>(in, [&](int count, D* i, D* o) { return fir.process(count, i, o); });
    compare(name, out, refFir(wide(in.data(), in.size()), wide(taps.taps, taps.size)), limMax, limRms);
}

// Filtro do piloto: entrada real, taps complexos. Entre os trechos troca os taps (maior, menor) e
// por fim faz reset; a referencia mantem o historico da entrada na troca e o zera no reset.
static void testRealFir(const std::string& name, dsp::tap<complex_t>& taps, dsp::tap<complex_t>& longer,
                        dsp::tap<complex_t>& shorter, unsigned int seed, double limMax, double limRms) {
    dsp::filter::RealComplexFIR fir;
    fir.init(NULL, taps);
    std::vector<complex_t> out;
    std::vector<cd> ref, hist;
    auto segment = [&](dsp::tap<complex_t>& t, unsigned int s) {
        std::vector<float> in = noise<float>(40000, s);
        auto o = inBlocks<float, complex_t>(in, [&](int count, float* i, complex_t* o) { return fir.process(count, i, o); });
        out.insert(out.end(), o.begin(), o.end());
        std::vector<cd> x = wide(in.data(), in.size());
        size_t skip = hist.size();
        hist.insert(hist.end(), x.begin(), x.end());
        std::vector<cd> y = refFir(hist, wide(t.taps, t.size));
        ref.insert(ref.end(), y.begin() + skip, y.end());
        // O filtro so guarda as ultimas size-1 amostras; o que e mais antigo vira zero numa troca para taps maiores
        std::fill(hist.begin(), hist.end() - (t.size - 1), cd(0.0));
    };
    segment(taps, seed);
    fir.setTaps(longer);
    segment(longer, seed + 1);
    fir.setTaps(shorter);
    segment(shorter, seed + 2);
    fir.setTaps(taps);
    segment(taps, seed + 3);
    fir.reset();
    hist.clear();
    segment(taps, seed + 4);
    compare(name, out, ref, limMax, limRms);
}

template <class D>
static void testDecim(const std::string& name, dsp::tap<float>& taps, int decim, unsigned int seed, double limMax, double limRms) {
    std::vector<D> in = noise<D>(60000, seed);
    dsp::filter::DecimatingFIR<D, float> fir;
    fir.init(NULL, taps, decim);
    auto out = inBlocks<D, D>(in, [&](int count, D* i, D* o) { return fir.process(count, i, o); });
    compare(name, out, refFir(wide(in.data(), in.size()), wide(taps.taps, taps.size), decim), limMax, limRms);
}

template <class D>
static void testPolyphase(const std::string& name, int interp, int decim, unsigned int seed, double limMax, double limRms) {
    dsp::tap<float> taps = dsp::taps::lowPass(0.45 / std::max(interp, decim), 0.05 / std::max(interp, decim), 1.0);
    for (unsigned int i = 0; i < taps.size; i++) { taps.taps[i] *= (float)interp; }
    std::vector<double> h(taps.taps, taps.taps + taps.size);
    std::vector<D> in = noise<D>(30000, seed);
    dsp::multirate::PolyphaseResampler<D> resamp;
    resamp.init(NULL, interp, decim, taps);
    auto out = inBlocks<D, D>(in, [&](int count, D* i, D* o) { return resamp.process(count, i, o); });
    compare(name, out, refResample(wide(in.data(), in.size()), h, interp, decim), limMax, limRms);
    dsp::taps::free(taps);
}

// RationalResampler completo: pre-decimador em potencia de 2 (coeficientes de decim::plans) + polifasico.
// predec, interp e decim sao os esperados para o par de taxas; a referencia projeta os proprios taps.
template <class D>
static void testRational(const std::string& name, double inRate, double outRate, int predec, int interp, int decim,
                         int samples, unsigned int seed, double limMax, double limRms) {
    std::vector<D> in = noise<D>(samples, seed);
    dsp::multirate::RationalResampler<D> resamp;
    resamp.init(NULL, inRate, outRate);
    auto out = inBlocks<D, D>(in, [&](int count, D* i, D* o) { return resamp.process(count, i, o); });

    std::vector<cd> ref = wide(in.data(), in.size());
    auto plan = dsp::multirate::decim::plans[(int)log2(predec) - 1];
    for (unsigned int s = 0; s < plan.stageCount; s++) {
        std::vector<cd> h = wide(plan.stages[s].taps, plan.stages[s].tapcount);
        ref = refFir(ref, h, plan.stages[s].decimation);
    }
    double midRate = inRate / predec;
    double bandwidth = std::min(inRate, outRate) / 2.0;
    std::vector<double> h = refLowPass(bandwidth, bandwidth * 0.1, midRate * interp);
    for (double& v : h) { v *= interp; }
    compare(name, out, refResample(ref, h, interp, decim), limMax, limRms);
}

static void testQuadrature(double limMax, double limRms) {
    const double deviation = 75000.0, samplerate = 250000.0;
    const double radsPerUnit = 2.0 * PI * deviation / samplerate;

    // Fase com passos aleatorios em (-pi, pi) e amplitude variavel; de vez em quando um passo colado em +-pi
    std::vector<float> r = noise<float>(100000, 71);
    std::vector<float> a = noise<float>(r.size(), 72);
    std::vector<complex_t> in(r.size());
    double phase = 0.0;
    for (size_t i = 0; i < in.size(); i++) {
        double step = (i % 101 == 0) ? (r[i] < 0 ? -1.0 : 1.0) * (PI - 1e-6) : r[i] * PI;
        phase += step;
        double amp = 0.01 + fabs(a[i]);
        in[i] = complex_t{ (float)(amp * cos(phase)), (float)(amp * sin(phase)) };
    }
    in[500] = complex_t{ 0.0f, 0.0f };

    dsp::demod::Quadrature demod;
    demod.init(NULL, deviation, samplerate);
    auto out = inBlocks<complex_t, float>(in, [&](int count, complex_t* i, float* o) { return demod.process(count, i, o); });

    // Erro de fase em radianos, modulo 2pi: +pi e -pi sao o mesmo angulo
    double maxErr = 0.0, sumSq = 0.0, last = 0.0;
    int wraps = 0;
    for (size_t i = 0; i < out.size(); i++) {
        double cur = atan2((double)in[i].im, (double)in[i].re);
        double diff = cur - last;
        last = cur;
        if (fabs(diff) > PI) { wraps++; }
        double e = remainder((double)out[i] * radsPerUnit - diff, 2.0 * PI);
        // Em torno da amostra zero a fase e indefinida (diferenca de atan2 e produto conjugado respondem
        // valores diferentes e ambos validos): so se exige a faixa principal
        if (i == 500 || i == 501) { e = 0.0; }
        // Alem do angulo, a saida precisa estar na faixa principal
        if (!(fabs((double)out[i] * radsPerUnit) <= PI + 1e-5)) { e = INFINITY; }
        maxErr = std::max(maxErr, fabs(e));
        sumSq += e * e;
    }
    report("quadratura FM, fase (rad)", maxErr, sumSq, out.size(), in.size(), limMax, limRms);
    if (wraps < 1000) {
        printf("FAIL entrada da quadratura quase nao cruza +-pi: %d\n", wraps);
        failures++;
    }
}

// Passa-baixa de audio decimado por 5 do BroadcastFM contra o caminho anterior: a mesma classe sem
// passa-baixa seguida do FIR a 250 kHz, do qual so valem as amostras 0, 5, 10...
static void testBroadcastDecim(const std::string& name, bool stereo, double limMax, double limRms) {
    const double fs = 250000.0;
    std::vector<float> n = noise<float>(100003, 81);
    std::vector<complex_t> in(n.size());
    double phase = 0.0;
    for (size_t i = 0; i < in.size(); i++) {
        double t = (double)i / fs;
        double sum = sin(2.0 * PI * 1000.0 * t) + sin(2.0 * PI * 3700.0 * t);
        double dif = sin(2.0 * PI * 1000.0 * t) - sin(2.0 * PI * 3700.0 * t);
        double mpx = 0.2 * sum + 0.2 * dif * sin(2.0 * PI * 38000.0 * t) + 0.09 * sin(2.0 * PI * 19000.0 * t) + 0.02 * n[i];
        phase += 2.0 * PI * 75000.0 * mpx / fs;
        in[i] = complex_t{ (float)cos(phase), (float)sin(phase) };
    }

    dsp::demod::BroadcastFM full, decim;
    full.init(NULL, 75000.0, fs, stereo, false, true);
    decim.init(NULL, 75000.0, fs, stereo, true, true);
    std::vector<float> rdsBlock(16384), rdsFull, rdsDecim;
    auto run = [&](dsp::demod::BroadcastFM& fm, std::vector<float>& rds) {
        return inBlocks<complex_t, stereo_t>(in, [&](int count, complex_t* i, stereo_t* o) {
            int rdsCount = 0;
            int outCount = fm.process(count, i, o, rdsCount, rdsBlock.data());
            rds.insert(rds.end(), rdsBlock.begin(), rdsBlock.begin() + rdsCount);
            return outCount;
        });
    };
    std::vector<stereo_t> a = run(full, rdsFull);
    std::vector<stereo_t> b = run(decim, rdsDecim);

    // Referencia: o FIR sem decimacao em cada canal (o codigo anterior)
    dsp::tap<float> taps = dsp::taps::lowPass(15000.0, 4000.0, fs);
    std::vector<float> l(a.size()), r(a.size());
    for (size_t i = 0; i < a.size(); i++) { l[i] = a[i].l; r[i] = a[i].r; }
    dsp::filter::FIR<float, float> lFir, rFir;
    lFir.init(NULL, taps);
    rFir.init(NULL, taps);
    auto lOut = inBlocks<float, float>(l, [&](int count, float* i, float* o) { return lFir.process(count, i, o); });
    auto rOut = inBlocks<float, float>(r, [&](int count, float* i, float* o) { return rFir.process(count, i, o); });
    std::vector<cd> ref;
    for (size_t i = 0; i < lOut.size(); i += 5) { ref.push_back(cd(lOut[i], rOut[i])); }

    compare(name, b, ref, limMax, limRms);
    compare(name + " RDS", rdsDecim, wide(rdsFull.data(), rdsFull.size()), 0.0, 0.0);
    if (full.getAudioSamplerate() != fs || decim.getAudioSamplerate() != 50000.0) {
        printf("FAIL taxa de audio do BroadcastFM\n");
        failures++;
    }
    dsp::taps::free(taps);
}

// Coeficientes usados pelos filtros da FM, contra o projeto em dupla precisao
static void testTaps(dsp::tap<float>& audio, dsp::tap<complex_t>& pilot, double samplerate) {
    std::vector<double> h = refLowPass(15000.0, 4000.0, samplerate);
    compare("taps lowPass audio", std::vector<float>(audio.taps, audio.taps + audio.size),
            std::vector<cd>(h.begin(), h.end()), 5e-9, 8e-10);

    // Passa-faixa complexo: passa-baixa de meia largura (contagem impar) deslocado para 19 kHz.
    // A fase segue dsp::taps::bandPass, que conta n = i - N + 0.5
    int count = (int)(3.8 * samplerate / 3000.0);
    if (!(count % 2)) { count++; }
    std::vector<double> lp = refSinc(count, 250.0, samplerate);
    std::vector<cd> ref(count);
    for (int i = 0; i < count; i++) {
        ref[i] = std::polar(1.0, -2.0 * PI * 19000.0 / samplerate * ((double)(i - count) + 0.5)) * lp[i];
    }
    compare("taps bandPass piloto", std::vector<complex_t>(pilot.taps, pilot.taps + pilot.size), ref, 2e-8, 3.5e-9);
}

// Cadeia do VFO com o filtro de canal dentro do polifasico: confere a saida com a referencia e que o
// filtro foi (ou nao) absorvido como esperado.
static void testChannelMerge(const std::string& name, double inRate, double outRate, double bandwidth, int predec, int interp,
                             int decim, bool merged, unsigned int seed, double limMax, double limRms) {
    std::vector<complex_t> in = noise<complex_t>(80000, seed);
    dsp::multirate::RationalResampler<complex_t> resamp;
    resamp.init(NULL, inRate, outRate);
    resamp.setChannelFilter(bandwidth / 2.0, bandwidth / 20.0);
    if (resamp.hasChannelFilter() != merged) {
        printf("FAIL %s: filtro de canal %s\n", name.c_str(), merged ? "nao absorvido" : "absorvido");
        failures++;
        return;
    }
    auto out = inBlocks<complex_t, complex_t>(in, [&](int count, complex_t* i, complex_t* o) { return resamp.process(count, i, o); });

    std::vector<cd> ref = wide(in.data(), in.size());
    if (predec > 1) {
        auto plan = dsp::multirate::decim::plans[(int)log2(predec) - 1];
        for (unsigned int s = 0; s < plan.stageCount; s++) {
            ref = refFir(ref, wide(plan.stages[s].taps, plan.stages[s].tapcount), plan.stages[s].decimation);
        }
    }
    double midRate = inRate / predec;
    double cutoff = merged ? bandwidth / 2.0 : std::min(inRate, outRate) / 2.0;
    double trans = merged ? bandwidth / 20.0 : cutoff * 0.1;
    std::vector<double> h = refLowPass(cutoff, trans, midRate * interp);
    for (double& v : h) { v *= interp; }
    compare(name, out, refResample(ref, h, interp, decim), limMax, limRms);
}

// Ganho (dB) para um tom complexo na entrada, medido na saida
template <class F>
static double toneGain(double inRate, double freq, F process) {
    std::vector<complex_t> in(65536);
    for (size_t i = 0; i < in.size(); i++) {
        double a = 2.0 * PI * freq * (double)i / inRate;
        in[i] = { (float)cos(a), (float)sin(a) };
    }
    auto out = inBlocks<complex_t, complex_t>(in, process);
    double sum = 0.0;
    size_t first = out.size() / 4;
    for (size_t i = first; i < out.size(); i++) { sum += (double)out[i].re * out[i].re + (double)out[i].im * out[i].im; }
    return 10.0 * log10(sum / (double)(out.size() - first) + 1e-30);
}

// VFO de FM larga (1.024 MS/s -> 250k, 200 kHz) contra a cadeia anterior (reamostrador + filtro de canal):
// mesma resposta na faixa passante e rejeicao suficiente fora dela.
static void testVfoResponse() {
    const double inRate = 1024000.0;
    dsp::channel::RxVFO vfo;
    vfo.init(NULL, inRate, 250000.0, 200000.0, 0.0);
    vfo.out.free();
    dsp::tap<float> chan = dsp::taps::lowPass(100000.0, 10000.0, 250000.0);
    static const double freqs[] = { 1000, 53000, -75000, 85000, 95000, 100000, 115000, 140000, -160000, 200000, 300000, -450000 };
    for (double freq : freqs) {
        dsp::multirate::RationalResampler<complex_t> resamp;
        resamp.init(NULL, inRate, 250000.0);
        dsp::filter::FIR<complex_t, float> fir;
        fir.init(NULL, chan);
        double before = toneGain(inRate, freq, [&](int count, complex_t* i, complex_t* o) {
            int n = resamp.process(count, i, o);
            fir.process(n, o, o);
            return n;
        });
        vfo.reset();
        double now = toneGain(inRate, freq, [&](int count, complex_t* i, complex_t* o) { return vfo.process(count, i, o); });
        // Na faixa ate 95 kHz: igual a antes; alem de 110 kHz: pelo menos 70 dB de rejeicao
        bool ok = fabs(freq) <= 100000 ? fabs(now - before) <= 0.05 : now <= -70.0;
        printf("%-4s VFO WFM %8.0f Hz: antes %8.2f dB, agora %8.2f dB\n", ok ? "ok" : "FAIL", freq, before, now);
        if (!ok) { failures++; }
    }
    dsp::taps::free(chan);
}

// Muda a largura com o sinal correndo: um tom dentro da faixa nao pode sofrer corte nem estalo
static void testVfoRetune(const std::string& name, double outRate, double tone, std::vector<double> widths) {
    const double inRate = 1024000.0;
    dsp::channel::RxVFO vfo;
    vfo.init(NULL, inRate, outRate, widths[0], 0.0);
    vfo.out.free();
    std::vector<complex_t> in(8192), block(16384);
    double phase = 0.0, lo = 1e9, hi = 0.0, base = 0.0;
    for (size_t w = 0; w < widths.size(); w++) {
        vfo.setBandwidth(widths[w]);
        double wlo = 1e9, whi = 0.0;
        int first = -1, pos = 0;
        for (int b = 0; b < 24; b++) {
            for (auto& v : in) {
                v = { (float)cos(phase), (float)sin(phase) };
                phase = fmod(phase + 2.0 * PI * tone / inRate, 2.0 * PI);
            }
            int n = vfo.process(in.size(), in.data(), block.data());
            if (!w && b < 8) { continue; } // transitorio inicial
            for (int i = 0; i < n; i++) {
                double mag = sqrt((double)block[i].re * block[i].re + (double)block[i].im * block[i].im);
                if (base == 0.0) { base = mag; } // ganho do tom em regime
                mag /= base;
                lo = std::min(lo, mag);
                hi = std::max(hi, mag);
                wlo = std::min(wlo, mag);
                whi = std::max(whi, mag);
                if (first < 0 && fabs(mag - 1.0) > 0.03) { first = pos + i; }
            }
            pos += n;
        }
        if (first >= 0) { printf("     %s largura %.0f: %.4f a %.4f, desde a amostra %d\n", name.c_str(), widths[w], wlo, whi, first); }
    }
    bool ok = lo > 0.97 && hi < 1.03;
    printf("%-4s %-34s modulo entre %.4f e %.4f\n", ok ? "ok" : "FAIL", name.c_str(), lo, hi);
    if (!ok) { failures++; }
}

int main() {
    // Mesmos projetos de filtro de dsp::demod::BroadcastFM
    const double fs = 250000.0;
    dsp::tap<float> audio = dsp::taps::lowPass(15000.0, 4000.0, fs);
    dsp::tap<complex_t> pilot = dsp::taps::bandPass<complex_t>(18750.0, 19250.0, 3000.0, fs, true);

    testTaps(audio, pilot, fs);
    testFir<float, float>("FIR float, taps float (audio)", audio, 11, 3e-7, 4e-8);
    testFir<complex_t, complex_t>("FIR complex, taps complex (piloto)", pilot, 12, 3e-8, 4e-9);
    testFir<complex_t, float>("FIR complex, taps float", audio, 13, 3.5e-7, 5e-8);
    testFir<stereo_t, float>("FIR stereo, taps float", audio, 14, 3e-7, 5e-8);

    // Taxas diferentes so para mudar o tamanho dos taps
    dsp::tap<complex_t> pilotLong = dsp::taps::bandPass<complex_t>(18750.0, 19250.0, 3000.0, 312500.0, true);
    dsp::tap<complex_t> pilotShort = dsp::taps::bandPass<complex_t>(18750.0, 19250.0, 3000.0, 192000.0, true);
    testRealFir("FIR real->complex (piloto)", pilot, pilotLong, pilotShort, 15, 3e-8, 4e-9);
    dsp::taps::free(pilotLong);
    dsp::taps::free(pilotShort);

    testDecim<float>("decimador FIR float /5", audio, 5, 21, 3e-7, 4e-8);
    testDecim<complex_t>("decimador FIR complex /4", audio, 4, 22, 3.5e-7, 5e-8);
    testDecim<stereo_t>("decimador FIR stereo /3", audio, 3, 23, 3e-7, 5e-8);

    testPolyphase<float>("polifasico float 3/7", 3, 7, 31, 3e-7, 6e-8);
    testPolyphase<complex_t>("polifasico complex 5/6", 5, 6, 32, 6e-7, 9e-8);
    testPolyphase<stereo_t>("polifasico stereo 160/147", 160, 147, 33, 6e-7, 9e-8);

    testRational<complex_t>("racional complex 2.4M->250k", 2400000.0, 250000.0, 8, 5, 6, 80000, 41, 4.5e-7, 5e-8);
    testRational<stereo_t>("racional stereo 250k->48k", 250000.0, 48000.0, 4, 96, 125, 80000, 42, 4.5e-7, 7e-8);
    // Caso do RDS: 7812.5 Hz apos o pre-decimador e arredondado para 7813, logo 5000/7813
    testRational<float>("racional float 250k->5k 5000/7813", 250000.0, 5000.0, 32, 5000, 7813, 200000, 43, 1.3e-7, 2.5e-8);

    testChannelMerge("VFO WFM 1.024M->250k bw200k", 1024000.0, 250000.0, 200000.0, 4, 125, 128, true, 44, 4.5e-7, 5e-8);
    testChannelMerge("VFO 2.4M->250k bw150k", 2400000.0, 250000.0, 150000.0, 8, 5, 6, true, 45, 4.5e-7, 5e-8);
    testChannelMerge("VFO WFM bw240k", 1024000.0, 250000.0, 240000.0, 4, 125, 128, true, 46, 4.5e-7, 5e-8);
    testChannelMerge("VFO 1.8M->250k, sem absorver", 1800000.0, 250000.0, 200000.0, 4, 5, 9, false, 47, 4.5e-7, 5e-8);
    testChannelMerge("VFO 128k->250k, sem absorver", 128000.0, 250000.0, 200000.0, 1, 125, 64, false, 49, 6e-7, 9e-8);
    testChannelMerge("VFO NFM, sem absorver", 1024000.0, 50000.0, 12500.0, 16, 25, 32, false, 48, 4.5e-7, 5e-8);
    testVfoResponse();
    testVfoRetune("troca de largura WFM", 250000.0, 10000.0, { 200000, 180000, 150000, 110000, 220000, 240000, 250000, 200000 });
    testVfoRetune("troca de largura NFM", 50000.0, 1000.0, { 12500, 10000, 16000, 12500 });
    testVfoRetune("troca de largura SSB", 24000.0, 500.0, { 2800, 2400, 3000, 2800 });

    testQuadrature(1.6e-6, 4e-7);

    testBroadcastDecim("BroadcastFM estereo /5", true, 3e-7, 4e-8);
    testBroadcastDecim("BroadcastFM mono /5", false, 3e-7, 4e-8);

    dsp::taps::free(audio);
    dsp::taps::free(pilot);
    printf("%d caso(s) com falha\n", failures);
    return failures ? 1 : 0;
}
