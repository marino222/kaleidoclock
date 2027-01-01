#pragma once
#include <stdint.h>

// Time: sets the system clock via NTP. Core 0 only.
//
// Every module on core 0 reads the system clock with now(). Nobody else talks
// to NTP (pool.ntp.org, asked once per hour). Without a battery the time is
// unknown after every power-on, until the first answer. Later the ESP32 counts
// on by itself when Wi-Fi is lost.
//
// The time zone is a setting (settings::setTimeZone), as a POSIX TZ line with
// the summer time rules, e.g. "CET-1CEST,M3.5.0,M10.5.0/3". poll() notices a
// change, the same way clock_engine notices a new grid size.

namespace time_source {

struct LocalTime {
    uint16_t year;       // 2027
    uint8_t  month;      // 1..12
    uint8_t  day;        // 1..31
    uint8_t  hour;       // 0..23
    uint8_t  minute;     // 0..59
    uint8_t  second;     // 0..59
};

// Sets the time zone and starts NTP. It answers once Wi-Fi is connected.
// Called once by main.cpp, after wifi_link::begin().
void begin();

// Applies a changed time zone. Asks NTP at once when Wi-Fi gets connected.
// Called in the control task loop.
void poll();

// The local time. False while the time is unknown: `out` stays untouched.
bool now(LocalTime* out);

// The next full minute: the local time it brings (second 0, summer time
// included), and the moment in millis(). So a movement can start early and end
// exactly then. False while the time is unknown.
bool nextMinute(LocalTime* out, uint32_t* atMs);

// Seconds since the last NTP answer, for `info`. 0xFFFFFFFF = none yet.
uint32_t secondsSinceSync();

}  // namespace time_source
