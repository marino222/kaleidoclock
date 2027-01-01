#include "time_source.h"

#include <atomic>
#include <string.h>
#include <time.h>
#include <Arduino.h>
#include <esp_sntp.h>
#include <esp_timer.h>
#include "settings.h"
#include "wifi_link.h"

namespace time_source {

namespace {

constexpr const char* SERVER = "pool.ntp.org";

// 2025-01-01 in Unix time. Without a set clock the ESP32 counts from 1970, so
// anything later than this was set. It also survives a reboot without a power
// cut, e.g. after an update: then the time is known at once.
constexpr time_t EARLIEST_VALID = 1735689600;

char appliedZone[settings::MAX_TIME_ZONE + 1] = "";
bool wasConnected = false;

// Seconds since power-on of the last NTP answer, 0 = none yet. Written by the
// network task, read by the control task.
std::atomic<uint32_t> syncedAtS{0};

uint32_t uptimeS() { return uint32_t(esp_timer_get_time() / 1000000); }

// Runs in the network task: only notes the moment.
void onSync(struct timeval*) { syncedAtS = uptimeS() + 1; }   // + 1: never 0

void applyZone() {
    strlcpy(appliedZone, settings::timeZone(), sizeof(appliedZone));
    setenv("TZ", appliedZone, 1);
    tzset();
}

}  // namespace

void begin() {
    sntp_set_time_sync_notification_cb(onSync);
    configTzTime(settings::timeZone(), SERVER);   // zone and NTP
    applyZone();
}

void poll() {
    if (strcmp(appliedZone, settings::timeZone()) != 0) applyZone();

    // Without Wi-Fi, NTP asks less and less often, up to minutes apart.
    // So ask again at once when the connection is there.
    const bool connected = wifi_link::state() == wifi_link::STATE_CONNECTED;
    if (connected && !wasConnected) esp_sntp_restart();
    wasConnected = connected;
}

bool now(LocalTime* out) {
    const time_t unixTime = time(nullptr);
    if (unixTime < EARLIEST_VALID) return false;
    struct tm t;
    localtime_r(&unixTime, &t);   // applies the zone and the summer time
    *out = {uint16_t(t.tm_year + 1900), uint8_t(t.tm_mon + 1), uint8_t(t.tm_mday),
            uint8_t(t.tm_hour), uint8_t(t.tm_min), uint8_t(t.tm_sec)};
    return true;
}

uint32_t secondsSinceSync() {
    const uint32_t at = syncedAtS;
    return at == 0 ? 0xFFFFFFFF : uptimeS() + 1 - at;
}

}  // namespace time_source
