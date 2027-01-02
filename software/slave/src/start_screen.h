#pragma once
#include <stdint.h>

// When a node that is not ready starts to say so (core 1). Called by renderer.
//
// At power-on the screen only shows a dot: the address and the first data
// normally arrive within seconds. Without hardware, so it is tested on the PC.

namespace start_screen {

constexpr uint32_t PATIENCE_MS = 5000;

struct Timer {
    uint32_t since      = 0;       // millis() when the waiting began
    bool     running    = false;   // false until the first call
    bool     hadAddress = false;
    bool     late       = false;   // stays set, so millis() may wrap around
};

// Call on every pass. True once more than PATIENCE_MS have passed since the
// waiting began: at the first call, or when the address was lost. Getting an
// address does not start it again.
bool isLate(Timer& timer, uint32_t now, bool addressValid);

}  // namespace start_screen
