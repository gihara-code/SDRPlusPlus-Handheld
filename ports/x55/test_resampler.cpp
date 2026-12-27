// DSP-01: the rate ratios the radio uses, including interpolation (where the
// pre-decimator exponent used to be negative), against an ideal tone. Built
// with the undefined-behaviour sanitizer in trap mode.
#undef NDEBUG
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

#include "dsp/multirate/rational_resampler.h"

// Fits amplitude of a tone of this frequency and returns it with the residual.
static void fit(const std::vector<float>& signal, double frequency, double rate, double& amplitude, double& residual) {
    double s = 0, c = 0, ss = 0, cc = 0, sc = 0;
    for (size_t i = 0; i < signal.size(); ++i) {
        double phase = 2.0 * M_PI * frequency * i / rate, si = std::sin(phase), co = std::cos(phase);
        s += signal[i] * si; c += signal[i] * co; ss += si * si; cc += co * co; sc += si * co;
    }
    double det = ss * cc - sc * sc, a = (s * cc - c * sc) / det, b = (c * ss - s * sc) / det;
    double error = 0;
    for (size_t i = 0; i < signal.size(); ++i) {
        double phase = 2.0 * M_PI * frequency * i / rate;
        double d = signal[i] - a * std::sin(phase) - b * std::cos(phase);
        error += d * d;
    }
    amplitude = std::hypot(a, b);
    residual = std::sqrt(error / signal.size());
}

static void check(double in, double out) {
    dsp::multirate::RationalResampler<float> resampler;
    resampler.init(NULL, in, out);
    const double tone = std::min(in, out) / 20.0;
    std::vector<float> input(1024), output(1024 * 40), all;
    uint64_t n = 0;
    while (all.size() < (size_t)out) { // about one second
        for (float& v : input) { v = (float)(0.5 * std::sin(2.0 * M_PI * tone * n++ / in)); }
        int count = resampler.process(input.size(), input.data(), output.data());
        all.insert(all.end(), output.begin(), output.begin() + count);
    }
    std::vector<float> settled(all.begin() + all.size() / 4, all.end());
    double amplitude, residual;
    fit(settled, tone, out, amplitude, residual);
    double expected = (double)n * out / in;
    std::fprintf(stderr, "%.0f -> %.0f: amplitude %.4f residual %.5f n %zu expected %.0f\n", in, out, amplitude, residual, all.size(), expected);
    assert(std::abs(20.0 * std::log10(amplitude / 0.5)) < 0.5 && residual < 0.005); // passband within 0.5 dB
    assert(std::abs((double)all.size() - expected) < 8.0 + out / in);
}

int main() {
    check(15000, 48000);  // AM
    check(24000, 48000);  // USB / LSB
    check(3000, 48000);   // CW
    check(48000, 48000);  // equal
    check(250000, 48000); // WFM audio
    check(384000, 48000); // power of two decimation
    check(48000, 44100);
    check(2400000, 250);  // beyond any pre-decimator step
    // Invalid rates must do nothing rather than compute on them.
    dsp::multirate::RationalResampler<float> resampler;
    resampler.init(NULL, 48000, 48000);
    for (double bad : { 0.0, -1.0, (double)NAN, (double)INFINITY }) {
        resampler.setInSamplerate(bad);
        resampler.setOutSamplerate(48000);
    }
    std::printf("resampler: ok\n");
    return 0;
}
