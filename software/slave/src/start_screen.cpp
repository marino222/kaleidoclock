#include "start_screen.h"   // own interface

namespace start_screen {

bool isLate(Timer& t, uint32_t now, bool addressValid) {
    const bool lost = t.hadAddress && !addressValid;
    t.hadAddress = addressValid;
    if (!t.running || lost) {
        t.running = true;
        t.since   = now;
        t.late    = false;
    }
    if (now - t.since > PATIENCE_MS) t.late = true;
    return t.late;
}

}  // namespace start_screen
