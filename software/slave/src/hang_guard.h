#pragma once

// Restarts the node when a core hangs, with the RP2040's watchdog timer.
//
// Without it a node whose display core (core 1) has crashed keeps its last picture
// until the power is cut. It can't even take a firmware update: writing to flash
// first waits for the other core to stand still, and a crashed one never answers.
//
// Core 1 reports with every loop that it runs. Core 0 feeds the watchdog only if
// that report is fresh. So a hang of either core ends in a restart after TIMEOUT_MS
// at the latest plus FRESH_MS.
//
// After 3 such restarts in a row, each within a minute, the guard stays off until
// the next power-on. A firmware that always trips it would otherwise never run
// long enough to be replaced over the bus.

namespace hang_guard {

// Core 0, at the end of setup().
void begin();

// Core 0, in loop(). Must be called more often than every TIMEOUT_MS: a flash
// write (119 ms) and the start of an update are far below it.
void poll();

// Core 1, in loop1().
void displayRuns();

}  // namespace hang_guard
