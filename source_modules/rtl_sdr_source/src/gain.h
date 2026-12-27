#pragma once
#include <stddef.h>

// The saved gain is a position in the tuner's gain list, which changes with the
// dongle and may be empty: keep it inside whatever this one offers.
inline int clampGainIndex(int index, size_t count) {
    if (!count || index < 0) { return 0; }
    return (size_t)index >= count ? (int)count - 1 : index;
}
