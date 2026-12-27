#pragma once
#include <fftw3.h>

// A forward FFT plan with its buffers: replanned only when the size changes,
// and the old plan destroyed before its buffers go.
class FFTPlan {
public:
    FFTPlan() = default;
    FFTPlan(const FFTPlan&) = delete;
    ~FFTPlan() { release(); }

    // false (and the current plan kept) if the new one cannot be made.
    bool resize(int newSize) {
        if (plan && newSize == count) { return true; }
        fftwf_complex* newIn = (fftwf_complex*)fftwf_malloc(newSize * sizeof(fftwf_complex));
        fftwf_complex* newOut = (fftwf_complex*)fftwf_malloc(newSize * sizeof(fftwf_complex));
        fftwf_plan newPlan = newIn && newOut ? fftwf_plan_dft_1d(newSize, newIn, newOut, FFTW_FORWARD, FFTW_ESTIMATE) : nullptr;
        if (!newPlan) {
            fftwf_free(newIn);
            fftwf_free(newOut);
            return false;
        }
        release();
        in = newIn;
        out = newOut;
        plan = newPlan;
        count = newSize;
        return true;
    }

    int size() const { return count; }

    fftwf_complex* in = nullptr;
    fftwf_complex* out = nullptr;
    fftwf_plan plan = nullptr;

private:
    void release() {
        if (!plan) { return; }
        fftwf_destroy_plan(plan);
        fftwf_free(in);
        fftwf_free(out);
        plan = nullptr;
        in = out = nullptr;
        count = 0;
    }

    int count = 0;
};
