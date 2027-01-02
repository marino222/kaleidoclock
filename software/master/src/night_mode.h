#pragma once

// Night mode: between two times of day the displays are darker, and the hands
// move calmly. Core 0.
//
// The values are a setting (settings::Night). This module only compares them
// with the local time and tells settings when to use the brightness of the night.
// While the time is unknown it is day.

namespace night_mode {

// Called in the control task loop. After a change of the night's brightness it
// shows it for a few seconds, also by day.
void poll();

// True between the two times, also if the night mode is off. The web page can
// follow this: dark at night.
bool isNight();

// True if the minute changes should be calm now: only transitions::DIRECT.
bool isCalm();

}  // namespace night_mode
