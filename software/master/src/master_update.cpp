#include "master_update.h"

#include <string.h>
#include <Arduino.h>
#include <Update.h>
#include "notice.h"
#include "wifi_link.h"

namespace master_update {

namespace {

// Time for core 1 to put the first notice on the bus, before flash writes stop
// it, and the last one, before the reboot.
constexpr uint32_t NOTICE_MS = 200;

// Every step is a few frames for every node. 72 nodes need some frame gaps each.
constexpr uint8_t PROGRESS_STEP = 5;   // percent

bool        running   = false;
const char* lastError = "";
size_t      imageSize = 0;
size_t      written   = 0;
uint8_t     shownPct  = 0;

void fail(const char* why) {
    lastError = why;
    running   = false;
    Update.abort();
    notice::masterFailed();
}

}  // namespace

bool begin(const char* password, size_t size) {
    running = false;
    if (strcmp(password, wifi_link::apPassword()) != 0) { lastError = "wrong password"; return false; }
    if (size == 0 || !Update.begin(size))               { lastError = "wrong size";     return false; }
    running   = true;
    imageSize = size;
    written   = 0;
    shownPct  = 0;
    notice::masterProgress(0);
    delay(NOTICE_MS);
    return true;
}

void write(uint8_t* data, size_t len) {
    if (!running) return;
    if (Update.write(data, len) != len) { fail("not a firmware image, or a flash error"); return; }
    written += len;
    const uint8_t pct = uint8_t(written * 100ULL / imageSize);
    if (pct < shownPct + PROGRESS_STEP) return;
    shownPct = pct - pct % PROGRESS_STEP;
    notice::masterProgress(shownPct);
}

bool finish() {
    if (!running) return false;
    if (!Update.end()) { fail("image incomplete or damaged"); return false; }   // checks the image
    running = false;
    delay(NOTICE_MS);
    return true;
}

void cancel() {
    if (running) fail("connection lost");
}

const char* error() { return lastError; }

}  // namespace master_update
