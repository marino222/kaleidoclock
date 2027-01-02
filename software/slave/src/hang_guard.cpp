#include "hang_guard.h"     // own interface

#include <Arduino.h>        // rp2040, millis
#include <hardware/watchdog.h>

namespace hang_guard {

namespace {

constexpr uint32_t TIMEOUT_MS = 5000;    // the RP2040 allows 8388 at most
constexpr uint32_t FRESH_MS   = 2000;    // the longest picture takes well below 200 ms
constexpr uint32_t STABLE_MS  = 60000;   // running this long: the restarts in a row are over
constexpr uint32_t MAX_IN_ROW = 3;

// Scratch registers keep their value through a restart, not through a power cut.
// The SDK uses 4 to 7.
constexpr uint8_t  COUNT_REGISTER = 0;
constexpr uint32_t COUNT_MARK     = 0x48470000;   // tells our count from anything else

volatile bool reported = false;   // set by core 1, cleared by core 0
uint32_t      lastMs   = 0;       // when core 0 last saw a report
bool          on       = false;

uint32_t readCount() {
    const uint32_t value = watchdog_hw->scratch[COUNT_REGISTER];
    return (value & 0xFFFF0000) == COUNT_MARK ? value & 0xFFFF : 0;
}

void writeCount(uint32_t count) { watchdog_hw->scratch[COUNT_REGISTER] = COUNT_MARK | count; }

}  // namespace

void begin() {
    const bool     wasHung = rp2040.getResetReason() == RP2040::WDT_RESET;
    const uint32_t inRow   = wasHung ? readCount() + 1 : 0;
    writeCount(inRow);
    lastMs = millis();
    on     = inRow < MAX_IN_ROW;
    if (on) rp2040.wdt_begin(TIMEOUT_MS);
}

void poll() {
    if (!on) return;
    const uint32_t now = millis();
    if (reported) {
        reported = false;
        lastMs   = now;
    }
    if (now - lastMs < FRESH_MS) rp2040.wdt_reset();
    if (now > STABLE_MS && readCount() != 0) writeCount(0);
}

void displayRuns() { reported = true; }

}  // namespace hang_guard
