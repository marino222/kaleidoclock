#include "night_mode.h"

#include <Arduino.h>
#include "settings.h"
#include "time_source.h"

namespace night_mode {

namespace {

constexpr uint32_t PREVIEW_MS = 3000;

uint8_t  knownPct   = 255;     // the night's brightness at the last poll(), 255 = none yet
uint32_t previewAt  = 0;
bool     previewing = false;

}  // namespace

bool isNight() {
    time_source::LocalTime t;
    return time_source::now(&t) && settings::isNight(settings::night(), t.hour, t.minute);
}

bool isCalm() { return settings::night().on && settings::night().calm && isNight(); }

void poll() {
    const uint8_t pct = settings::night().brightnessPct;
    if (pct != knownPct) {
        previewing = knownPct != 255;
        previewAt  = millis();
        knownPct   = pct;
    }
    if (millis() - previewAt > PREVIEW_MS) previewing = false;
    settings::setDimmed(previewing || (settings::night().on && isNight()));
}

}  // namespace night_mode
