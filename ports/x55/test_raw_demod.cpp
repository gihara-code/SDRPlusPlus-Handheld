// DSP-08: RAW answers with a real rate when asked for its bandwidths before
// being initialised, even in memory full of garbage.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstring>
#include <new>

#include <imgui.h>
#include <module.h>
#include <gui/gui.h>
#include <gui/style.h>
#include <signal_path/signal_path.h>
#include <config.h>
#include <core.h>
#include <utils/optionlist.h>
#include "radio_interface.h"
#include "demod.h"

int main() {
    alignas(demod::RAW) static unsigned char memory[sizeof(demod::RAW)];
    std::memset(memory, 0xFF, sizeof(memory));
    // Never destroyed: the destructor stops a block that was never initialised.
    demod::RAW* raw = new (memory) demod::RAW();
    assert(raw->getDefaultBandwidth() == 48000.0);
    raw->AFSampRateChanged(44100.0); // as the radio does, with the stream's rate
    assert(raw->getDefaultBandwidth() == 44100.0 && raw->getMinBandwidth() == 44100.0 && raw->getMaxBandwidth() == 44100.0);
    std::printf("raw-demod: ok\n");
    return 0;
}
