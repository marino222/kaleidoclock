// Master firmware. Architecture: ../README.md.
//
// Only connects the modules:
//   core 0  control task: USB commands -> settings, clock_engine -> mailbox.
//           Wi-Fi, time, notices, web page
//   core 1  Arduino loop(): one frame every 16.7 ms, mailbox -> RS485 and ADDR.
//           During a slave update: update_tx instead of the frames
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include "addr_tx.h"
#include "bus_tx.h"
#include "clock_animator.h"
#include "clock_engine.h"
#include "grid_map.h"
#include "mailbox.h"
#include "night_mode.h"
#include "notice.h"
#include "replica.h"
#include "scheduler.h"
#include "settings.h"
#include "time_source.h"
#include "update_tx.h"
#include "usb_cmd.h"
#include "web_ui.h"
#include "wifi_link.h"

namespace {

constexpr uint32_t FRAME_US = 16667;   // 60 Hz

// Core 1's state. Not on the loop task's stack: together far too big.
// The copy of the mailbox (41 KB) is on the heap: with Wi-Fi, the classic ESP32
// has no room for it as a static. Reserved in setup(), never freed. Not in PSRAM,
// which is slow: core 1 reads it in every frame.
mailbox::State*             frame = nullptr;
grid_map::Map               gridMap;   // rebuilt when the settings change
protocol::GlobalClockUpdate update;
mailbox::Shown              shown;     // the same angles by grid position, for the replica
uint32_t                    nextFrameUs = 0;

// Core 0. Everything that decides or talks to the outside.
void controlTask(void*) {
    for (;;) {
        usb_cmd::poll();
        clock_engine::poll();
        replica::poll();         // right after clock_engine: both must see the same settings
        wifi_link::poll();
        time_source::poll();
        night_mode::poll();
        notice::poll();
        web_ui::poll();
        vTaskDelay(1);   // 1 ms: lets core 0's idle task run, or its watchdog fires
    }
}

}  // namespace

// setup() and loop() run on core 1 (the Arduino loop task).
void setup() {
    frame = static_cast<mailbox::State*>(heap_caps_calloc(1, sizeof(mailbox::State), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (frame == nullptr) abort();   // nothing works without it. Reboots
    mailbox::init();
    settings::begin();       // loads NVS, writes the mailbox
    clock_engine::begin();   // the clock look of every node
    usb_cmd::begin();
    wifi_link::begin();
    time_source::begin();
    web_ui::begin();
    addr_tx::begin();
    bus_tx::begin();
    clock_animator::begin();
    scheduler::begin();
    xTaskCreatePinnedToCore(controlTask, "control", 8192, nullptr, 1, nullptr, 0);
    nextFrameUs = micros();
}

void loop() {
    // Slave update: only update frames on RS485, no frame timing. ADDR keeps
    // running: a node rebooted by the update needs its address.
    if (update_tx::active()) {
        if (update_tx::tick(millis())) {
            scheduler::markAll();          // rebooted nodes have no init: everything at once
            nextFrameUs = micros();
        }
        addr_tx::tick(frame->settings, millis());
        return;
    }

    const uint32_t nowUs = micros();
    if (int32_t(nowUs - nextFrameUs) < 0) return;   // not yet: loop() runs again at once
    nextFrameUs += FRAME_US;                         // fixed steps: no drift
    if (int32_t(nowUs - nextFrameUs) >= 0) {         // fell far behind: start again from now
        nextFrameUs = nowUs + FRAME_US;
    }

    const int64_t          now     = esp_timer_get_time();   // the clock of the segments
    const uint32_t         nowMs   = millis();
    const mailbox::Changes changes = mailbox::take(*frame);
    if (changes.settings) gridMap = grid_map::build(frame->settings);
    if (changes.motion)   clock_animator::setMotion(frame->motion, now);

    clock_animator::step(now);
    clock_animator::toFrame(gridMap, update);
    bus_tx::sendClockUpdate(update);                  // first and on time
    clock_animator::toShown(shown);
    mailbox::setShown(shown);
    scheduler::fill(changes, *frame, gridMap, nowMs, bus_tx::send);
    addr_tx::tick(frame->settings, nowMs);
}
