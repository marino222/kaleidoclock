#pragma once
#include <stddef.h>
#include <stdint.h>

// Firmware update of the master itself over Wi-Fi. Core 0 only.
// The slaves' update is another module: update_tx.
//
//   pio run -d software/master -e <env>_ota -t upload
//
// The PC sends the image to the web server (web_ui.h, POST /api/update), and
// web_ui hands it over here piece by piece. So the PC needs no open port, as it
// would with ArduinoOTA, where the ESP32 connects back to the PC.
//
// The image goes into the unused one of the two firmware slots. finish() checks
// it and switches the slot. Anything that fails before leaves the running
// firmware as it is.
//
// Password: the one of the access point (wifi_link::apPassword()). The displays
// show it during the setup. On the PC it sits in a file that git ignores.
// Flash writes stop both cores again and again, so the hands would stutter:
// notice shows the progress on all displays instead.

namespace master_update {

// Starts an update of `size` bytes. False if the password is wrong, or the
// image does not fit into the slot.
bool begin(const char* password, size_t size);

// Writes the next piece. Does nothing after an error.
void write(uint8_t* data, size_t len);

// True if the whole image arrived and is valid: the next reboot starts it.
// False also if begin() refused.
bool finish();

// Gives up, e.g. when the connection is lost.
void cancel();

// Why the last update failed, as a short text for the PC.
const char* error();

}  // namespace master_update
