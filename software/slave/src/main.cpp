// Startup and the two loops. Only connects the modules.
// See software/slave/README.md for the architecture.
#include <Arduino.h>
#include <hardware/clocks.h>   // clock_configure

#include "mailbox.h"
#include "address.h"
#include "bus_rx.h"
#include "update.h"
#include "backlight.h"
#include "renderer.h"
#include "hang_guard.h"

// Startup handshake (from phase 3.2). arduino-pico starts core 1 before core 0
// enters setup(). Core 1 must wait until core 0 has set the SPI clock and the
// mailbox lock, or the display would come up on the 48 MHz USB clock.
static volatile bool coreZeroReady = false;

// arduino-pico: 8 KB of its own for core 1, not half of a shared 4 KB. The QR
// encoder needs more than a kilobyte on top of the drawing functions.
bool core1_separate_stack = true;

// ---- Core 0: RS485, ADDR chain, firmware update ----

void setup() {
    // Peripheral clock (SPI, UART) from the 133 MHz system clock instead of 48 MHz USB.
    clock_configure(clk_peri, 0, CLOCKS_CLK_PERI_CTRL_AUXSRC_VALUE_CLK_SYS,
                    clock_get_hz(clk_sys), clock_get_hz(clk_sys));
    mailbox::init();

    __sync_synchronize();      // make the two lines above visible to core 1 before the flag
    coreZeroReady = true;      // releases core 1

    update::begin();           // LittleFS, before the first update frame can arrive
    address::begin();
    bus_rx::begin();
    hang_guard::begin();       // last: from here on it has to be fed
}

void loop() {
    address::poll();
    bus_rx::poll();
    hang_guard::poll();
}

// ---- Core 1: display ----

void setup1() {
    while (!coreZeroReady) {}  // see the startup handshake above

    renderer::begin();         // panel black first: after a short power cut it still
    backlight::begin();        // holds the old picture, and the light would show it
}

void loop1() {
    renderer::draw();
    hang_guard::displayRuns();
}
