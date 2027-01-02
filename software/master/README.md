# Master

The firmware of the master: an ESP32-S3 that decides what the whole array shows and broadcasts it to all nodes over RS485. It also runs on a classic ESP32, but without the slave update. Its board is the [master PCB](../../pcb/master-pcb/README.md). The base principles are in the [software README](../README.md).

## Contents

- [Overview](#overview)
- [File map](#file-map)
- [Data flow](#data-flow)
- [Grid and orientation](#grid-and-orientation)
- [Wi-Fi and time](#wi-fi-and-time)
- [Web page](#web-page)
- [Showing the time](#showing-the-time)
- [Look](#look)
- [Night mode](#night-mode)
- [Firmware update of the slaves](#firmware-update-of-the-slaves)
- [USB commands](#usb-commands)
- [Build and flash](#build-and-flash)
- [Update over Wi-Fi](#update-over-wi-fi)

## Overview

The master decides, the slaves draw. The work is split across the two cores:

- **Core 0 decides** and talks to the outside: USB, Wi-Fi and the web UI. It stores the settings in NVS (the ESP32's key-value store in flash).
- **Core 1 sends**, every 16.7 ms. It computes the hand angles for this moment and puts them on the bus. It never waits for core 0.

They meet in the mailbox. Like on the slave, it holds state, not messages: the settings, the current motion, and per node the mode, the widget and the diagnostic mode. Core 1 copies it when it changed. One thing goes the other way: after every frame, core 1 leaves the finished angles there for the replica in the web page.

**Grid position and address.** Every node has two numbers. Above the mailbox a node is named by its **grid position** (x, y): x from the left, y from the top. Below the mailbox it is named by its **address** n: its slot in the protocol, the number its diagnostic screen shows. `grid_map` on core 1 is the only translator. A node is never named by a bare number.

```mermaid
flowchart LR
  subgraph core0 [Core 0: decide, nodes by grid position]
    usb_cmd
    web_ui
    web_api
    replica
    master_update
    wifi_link
    time_source
    notice
    sysclock[(system clock)]
    digits
    transitions
    choreographies
    movements
    clock_engine
    widget_engine
    settings
  end
  subgraph core1 [Core 1: send every 16.7 ms, nodes by address]
    clock_animator
    grid_map
    scheduler
    bus_tx
    addr_tx
    update_tx
  end
  USB([USB]) --> usb_cmd
  Browser([Browser]) <--> web_ui
  Router([Router]) <--> wifi_link
  usb_cmd --> wifi_link
  web_ui --> wifi_link
  web_ui -- open connection --> replica
  replica -- live angles, colors --> Browser
  web_ui -- firmware --> master_update
  master_update --> FLASH([unused firmware slot])
  usb_cmd --> settings
  usb_cmd --> clock_engine
  usb_cmd --> widget_engine
  web_ui -- settings, tests --> web_api
  web_api --> settings
  web_api --> clock_engine
  web_api -.-> widget_engine
  settings <--> NVS[(NVS)]
  wifi_link --> time_source
  time_source --> sysclock
  sysclock --> clock_engine
  digits --> clock_engine
  transitions --> clock_engine
  choreographies --> clock_engine
  movements --> clock_engine
  wifi_link --> notice
  time_source --> notice
  sysclock --> night_mode
  night_mode -- dimmed --> settings
  night_mode -- calm --> clock_engine
  notice -- hints --> widget_engine
  settings --> mailbox[(mailbox)]
  clock_engine -- motion, look per node --> mailbox
  widget_engine -- widget per node --> mailbox
  mailbox -- motion --> clock_animator
  mailbox -- state by grid position --> grid_map
  mailbox -- layout --> addr_tx
  clock_animator -- angles by grid position --> grid_map
  clock_animator -- finished angles --> mailbox
  mailbox -- finished angles --> replica
  grid_map -- angles by address --> bus_tx
  grid_map -- state by address --> scheduler
  scheduler -- inits, widgets, diagnostic, display --> bus_tx
  usb_cmd -- checked image --> update_tx
  update_tx --> bus_tx
  bus_tx --> RS485([RS485])
  addr_tx --> ADDR([ADDR])
```

Dotted: later. `wifi_link` connects the master to the home network. `time_source` sets the system clock, and every module on core 0 can read it. `notice` decides what the displays show while one of the two is missing.

## File map

Each module is a `.h`/`.cpp` pair. The header is its interface.

| Module / file | Job | Core | v1 |
| --- | --- | --- | --- |
| `main.cpp` | Startup, the control task on core 0 and the loop on core 1. Only connects the modules | both | ✅ |
| `include/board.h` | Pins per board (`esp32s3`, `esp32dev`) | – | ✅ |
| `usb_cmd` | Text commands over USB → `settings`, `clock_engine`, `widget_engine`. Receives the update image | 0 | ✅ |
| `http_server` | The ESP32's web server, but up to 5 connections at once. A silent one doesn't hold up the others | 0 | ✅ |
| `web_ui` | Serves the web page, the Wi-Fi setup and the time zone | 0 | ✅ |
| `web_api` | What the page can read and set: movements, look, display, arrangement, tests. Calls the same functions as `usb_cmd` | 0 | ✅ |
| `replica` | Sends the finished angles to every open web page (at most two), 20 times per second. The page draws the whole clock from them, live. Also says when a movement starts, and sends the travelling colors | 0 | ✅ |
| `master_update` | Writes a new master firmware into the unused firmware slot and switches to it | 0 | ✅ |
| `web/` | The page, see [Web page](#web-page) | – | ✅ |
| `tools/gzip_web.py` | Makes one compressed file out of `web/` before every build | – | ✅ |
| `tools/gen_zones.py` | Generates `zones.js` from the time zone data of a Linux PC | – | ✅ |
| `wifi_link` | Joins the home network. Opens its own access point for the setup if that fails. Keeps the passwords | 0 | ✅ |
| `time_source` | Sets the system clock via NTP, with the time zone | 0 | ✅ |
| `notice` | Decides what is on the displays besides the clock: ring, QR code, "No Wi-Fi", "No time", the numbers for the arrangement | 0 | ✅ |
| `night_mode` | Compares the local time with the hours of the night: darker displays, calm movement | 0 | ✅ |
| `settings` | The user's settings: layout, orientation, rotation, brightness, repeat period, time zone, digit style, movements, look of the hands, night. Loads them from NVS at boot, stores every change at once | 0 | ✅ |
| `clock_engine` | Clock mode: decides **what** the hands do and **when**, and writes it as a motion into the mailbox, plus the clock look of every node. Moves the travelling colors. Shows the time. `move` and the wave are for tests | 0 | ✅ |
| `digits` | The shapes of the digits: where the hands of a dial point | 0 | ✅ |
| `transitions` | The seven ways from one time to the next, as a motion per dial | 0 | ✅ |
| `choreographies` | The five choreographies: a figure, then the way to the time, as a motion per dial | 0 | ✅ |
| `movements` | All movements in one list, and their settings: level, mix, pace, timing and feel of each one. Picks the next one | 0 | ✅ |
| `color` | `ffa500` ↔ RGB565, the color format of the displays. The colors of a gradient | 0 | ✅ |
| `widget_engine` | Widget mode: builds the widget of one node: elements, where they sit on the display, fonts, texts | 0 | ✅ |
| `mailbox` | Hand-over between the cores. Holds state, not messages | both | ✅ |
| `clock_animator` | Clock mode: computes **where** every hand is **now** and how visible, from the motion. Holds the last position when a motion ends | 1 | ✅ |
| `grid_map` | Grid position ↔ address, from the layout and the orientation | 1 | ✅ |
| `scheduler` | Remembers what each node last got. Picks the frames for the gap: changes first, then repeats | 1 | ✅ |
| `bus_tx` | RS485: `CLOCK_UPDATE` every 16.7 ms, then the frames from `scheduler`. Sequence counter | 1 | ✅ |
| `addr_tx` | ADDR chain: `TRUNK` every 100 ms, from the layout | 1 | ✅ |
| `update_tx` | Slave update: replaces the normal frames by the update rounds | 1 | ✅ |

The protocol comes from [`shared/protocol.h`](../shared/protocol.h). `digits`, `transitions`, `choreographies`, `movements`, `color`, `clock_animator`, `grid_map` and `scheduler` touch no hardware and are unit-tested on the PC.

**Why `clock_animator` is on core 1.** Its angles change every frame. On core 0 a Wi-Fi burst could delay them, and the hands would stutter. What changes rarely, the decision, is on core 0 (`clock_engine`).

## Data flow

From a command to the bus:

1. A command calls `settings`, `clock_engine` or `widget_engine` on core 0. They write into the mailbox.
2. Every 16.7 ms, core 1 copies what changed.
3. `clock_animator` computes where every hand is at this moment. `grid_map` sorts the angles by address.
4. `bus_tx` broadcasts the angles of all nodes in one `CLOCK_UPDATE`. It always goes first, so it is always on time.
5. `scheduler` uses the rest of the frame for everything else: widgets, looks and settings that changed, then repeats.

Two ideas behind this:

- **The mailbox holds the motion, not the angles.** A motion says, for example, "turn to 90° within 2 s, starting at 12:35:00". Core 1 computes the angles from it and always starts where the hand is. So a hand never jumps, and a delay on core 0 doesn't make it stutter.
- **Everything is repeated every 5 s.** The slaves never transmit, so the master can't know that a node has rebooted. The repeat gives it its state back.

Details are in the headers: the motion in [`mailbox.h`](src/mailbox.h), the repeats and the bus timing in [`scheduler.h`](src/scheduler.h).

## Grid and orientation

The grid is exactly as big as the attached array. The layout (nodes per row, the same numbers as in `TRUNK`) sets its size. Four sizes exist, `layout` refuses all others:

| Grid | Nodes | Shows |
| --- | --- | --- |
| 8 x 3 | 24 | The time |
| 6 x 8 | 48 | Movements only, no digits yet |
| 12 x 6, 6 x 12 | 72 | Movements only, no digits yet |

A smaller test array is set up as 8 x 3 and shows its top left corner.

The ADDR chain decides which node is row r, pos p. The orientation decides its grid position. Row and pos belong to the ADDR chain only. Grid positions use x and y. Every row starts at the trunk, so there is no snake, and three switches cover every rectangular array:

| Switch | Values |
| --- | --- |
| Rows run | horizontally / vertically |
| Row 0 is | first / last (top / bottom, or left / right) |
| Pos 0 is | first / last (left / right, or top / bottom) |

To check it: the diagnostic screen shows address, row and pos on every node. If node 0 sits in the wrong corner, change the orientation. No rewiring. Widgets keep their grid position: a widget top right stays top right.

## Wi-Fi and time

The clock has no keyboard. To learn the home network, it opens its own Wi-Fi, the access point "Kaleidoclock". The displays show a QR code to join it, and its name and password as text.

| Situation | Access point |
| --- | --- |
| No network stored, or after `forget` | Opens at once |
| A newly entered network doesn't work | Opens after 30 s |
| No connection since power-on | Opens after 3 minutes. The stored network is still tried |
| Connected once, then lost | Stays closed. The clock keeps running and reconnects silently |

So a new router password needs no USB: unplug the clock, plug it in and wait 3 minutes.

What the displays show meanwhile:

| Situation | Displays |
| --- | --- |
| Power-on | A dot, then a turning ring on every display until the time is known |
| Time still unknown after 30 s | The ring. "No Wi-Fi" or "No time" on the first display |
| Access point open | QR code, name and password, address. The others: ring, or dark at the very first setup |
| A phone has joined it | QR code with the address of the page |

The ring is drawn by the slaves between hand 2 and hand 1. So it turns in step on all displays and needs no bus traffic of its own.

A phone that joins the access point opens the setup page by itself. At home the page is at `http://kaleidoclock.local`. It has no login: everyone in the home network can change the settings, but no page shows a password.

- **Passwords:** every clock makes its own random access point password at the first start. It and the home Wi-Fi password are in NVS, not encrypted. Only the displays show the first one, nothing shows the second one.
- **Transmit power:** 15 dBm, not the maximum. At full power the prototype loses packets ([tests/README.md](../../tests/README.md)).
- **Time:** from `pool.ntp.org`, once per hour. The clock has no battery, so after a power cut the time is unknown until the first answer.
- **Time zone:** a POSIX TZ line. It contains the summer time rules, so the change needs no code. The page translates the browser's time zone into this line.

Details are in the headers: [`wifi_link.h`](src/wifi_link.h), [`time_source.h`](src/time_source.h), [`notice.h`](src/notice.h).

## Web page

Plain JavaScript without a library. The browser keeps the page and only loads it again after a firmware update.

| File | Job |
| --- | --- |
| `index.html`, `style.css` | Structure and look, light and dark |
| `app.js` | Talks to the clock. The panels |
| `views.js` | The clock in the middle, drawn with the real proportions |
| `movement.js`, `movement.css` | The Movement panel: gallery, character, pace, advanced values, previews |
| `motion.js` | How the hands move, for the gallery pictures and the previews |
| `look.js` | The Look panel: finished looks, colors, gradients, advanced values |
| `arrange.js` | The four sizes. Arrangement by tapping displays 1 and 2 |
| `start.js` | The guide for a new clock |
| `zones.js` | Time zone table |

- **Finished looks** (Classic to Meadow) are a list in `look.js`. The clock only stores the colors and the direction of the gradient.
- **A character** (soft, even, brisk, playful) is a set of values in `movement.js`. The page writes them into each movement. The clock stores the character only as a label.
- **Light or dark** is stored in the browser: light, dark, like the device, or like the clock (dark at night).
- **Only changed values are sent.** Two open pages don't overwrite each other.
- **`motion.js` repeats the math of `clock_animator`, `transitions` and `choreographies`.** A change there needs the same change here.

## Showing the time

The time needs a grid of 8 x 3. On the larger grids the movement runs every minute too, and the hands end in one of the figures below.

- **Minute change:** the movement starts early enough to end at second 0. In between the hands rest.
- **Jump:** after power-on or a new time zone, the hands go straight to the right time within 3 s.

Two hands can't draw every digit completely. So there are two styles:

| Style | Look |
| --- | --- |
| `mechanical` (default) | Two hands per dial, as in a real clock. 3, 4, 6, 8 and 9 have a small gap. Unused dials rest at the lower left |
| `closed` | A third hand closes the gap. Unused dials of 1, 4 and 7 are black |

While the hands move, every dial shows two of them, also in the closed style. The third hand fades out at the start. It comes back in the last 12 % of the movement, and the unused dials go dark in the same time.

A movement runs at the minute change: a transition or a choreography. The level says which ones may run:

| Level | Movements |
| --- | --- |
| `lively` (default) | The choreographies |
| `calm` | The transitions except `direct` |
| `time` | Only `direct` |
| `mix` | The user's own choice. Transitions and choreographies together are fine |

The clock picks a random one of them, never the same twice in a row.

### Timing and feel

Every movement has its own:

| Value | Transition | Choreography |
| --- | --- | --- |
| Duration of the whole | 3 to 20 s | 12 to 45 s |
| Pause on the figure | – | 0 to 5 s |
| Speeding up + braking | at most 100 % | at most 50 % |
| Ending | `smooth`, `swing` past the target, `bounce` | the same |
| Size of the ending | 3 to 20° | the same |

`swing` and `bounce` come after the way and take less than a second. The pace (very slow to very fast) stretches or shortens all durations, within the limits above.

### Transitions

The hands go straight to the new time. In all but `direct` every dial takes part, also the black ones:

| Transition | Movement |
| --- | --- |
| `direct` | The shortest way. What stays the same doesn't move |
| `turn` | All hands clockwise, at least once around |
| `oppose` | Hand 1 clockwise, hand 2 counter-clockwise |
| `line` | All dials form parallel lines, turn together and split up again |
| `right` | A wave, column after column |
| `centre` | A wave, from the centre outwards |
| `wave` | Like `line`, but every dial is a bit further: the lines form a wave that runs across the clock |

### Choreographies

The hands form a figure, pause, then turn to the new time. They end exactly on it, no transition follows.

| Choreography | Figure | Way to the time |
| --- | --- | --- |
| `waves` | Vertical lines | All clockwise, column after column |
| `circle` | Rings around the centre | Hands against each other, from the centre outwards |
| `spiral` | All hands point to the centre | All clockwise, from the centre outwards |
| `loom` | Horizontal lines | Hands against each other, the lower half mirrored |
| `star` | Diagonals that meet in stars | Hands against each other, two extra turns |

Speeding up, braking and ending count for the way to the time. The way to the figure takes 22 % of the time without the pause.

**All hands turn equally fast.** Both hands of a dial keep their angle to each other, or mirror each other, until the one with the shorter way stops. Don't give both the same duration instead: then they drift apart. `course()` picks the speed, so that the last hand arrives at second 0.

The figures, the directions and the delays come from [clockclock24-replica](https://github.com/Vallasc/clockclock24-replica) (GPL-3.0). The defaults are about the speed there: 35 s, and 45 s for `star` with its extra turn.

To test on the 2x2: `view 6 0` moves it from the top left corner to the last digit.

## Look

Both hands of a display have one color. A gradient runs across the whole clock, for the hands and the background: from the left to the right, down, diagonal, or from the centre outwards. Every display has a single color at a time, so the protocol needs nothing extra.

**Travelling colors** (`travels`, default on): with every minute change the gradient of the hands moves once through the clock. It continues in mirrored form, so there is no hard edge, and ends as it started. The background stands still. Only a node whose color changed gets a `CLOCK_INIT`.

## Night mode

From one time of day until another, in the clock's local time:

- The displays use their own brightness for the night, 0 to 100 %. 0 % turns them off.
- Calm movement (optional): only `direct`, whatever the level. The colors stand still.

While the time is unknown it is day. So the setup is always readable.

## Firmware update of the slaves

The image comes over USB with its CRC32 (`u <size> <crc>`, sent by [`software/slave/tools/bus_update.py`](../slave/tools/bus_update.py)). Core 0 receives it into 4 KB blocks on the heap, while core 1 keeps sending the clock. This needs PSRAM: the image has 125 KB, and next to Wi-Fi a classic ESP32 has only ~50 KB left. It answers `error memory`.

1. **Check.** The master computes the CRC32 of what arrived. A mismatch: `error crc`, nothing goes on the bus. Without this check, a byte broken on USB would be broadcast with a matching CRC, and the slaves would install it.
2. **Rounds.** `update_tx` replaces all normal frames. 3 rounds of all chunks. After every 16 chunks (4 KB, one flash write on the slave): 238 ms pause, counted from the last byte on the wire. The pause is measured in [tests/README.md, OTA](../../tests/README.md). `TRUNK` keeps running.
3. **Install.** `UPDATE_INSTALL` every 100 ms for 2 s.
4. **Result.** 10 s silence: the array shows a dot, after 5 s with the new version, or "failed".
5. **Back.** Every node counts as changed, the normal frames resume.

The slave side is in the [slave README](../slave/README.md#firmware-update).

## USB commands

One line per command, one reply line. Every setting is stored in NVS at once. The web page calls the same functions, and every action on the page has a USB command too.

| Command | Effect |
| --- | --- |
| `layout v first first 3 3 3 3 3 3 3 3` | Rows `h`/`v`, row 0 `first`/`last`, pos 0 `first`/`last`, then the nodes per row |
| `rotation 1` | Display rotation 0–3 |
| `brightness 70` | 0–100 %. The master applies the gamma and sends the PWM duty |
| `repeat 5` | Repeat period P in seconds |
| `wave 90 [ms curve]` | Test pattern: wave, hand 1 at 90°/s. Optional ramp: `wave 180 1000 ease`. `wave 0` stops |
| `move 90 180 2000 bounce` | Motion: all hands to 90° and 180° within 2 s |
| `diag 1 0 1` / `diag all 0` | Diagnostic screen on or off, for the node at x = 1, y = 0 or for all |
| `text 1 0 22°C` | Text widget at x = 1, y = 0 |
| `clock 1 0` | That node back to the clock |
| `time` | Back to the time after `wave` or `move` |
| `style closed` | Digit style: `mechanical` or `closed` |
| `level lively` | Which movements run: `lively`, `calm`, `time` or `mix` |
| `mix waves line` | The movements of the level `mix`, one or more |
| `pace 2` | 0–4, very slow to very fast |
| `movement line 16 0 40 40 smooth 3` | One movement: duration and pause in s, speeding up and braking in %, ending `smooth`, `swing` or `bounce`, its size in degrees |
| `travels 1` | 1 = the hands' gradient travels with every minute change, 0 = it stands still |
| `play line` | Shows a movement now: back one minute, then forward again |
| `look ffffff 000000 90 10` | Color of the hands and the background, length in %, width in px. Ends a gradient |
| `gradient right c9a6ff 160f1c` | From the colors of `look` to these two: `right`, `down`, `diagonal`, `centre`. Or `gradient none` |
| `night 22:00 07:00 10 1` | Night mode: from, until, brightness in %, 1 = calm movement. `night off`, `night on` |
| `view 6 0` | Development: a small array shows another part of a large grid, here from x = 6, y = 0 on. Not stored |
| `wifi "name" "password"` | Joins this Wi-Fi. Open network: `""` |
| `forget` | Erases the stored Wi-Fi and opens the access point |
| `zone CET-1CEST,M3.5.0,M10.5.0/3` | Time zone as a POSIX TZ line |
| `info` | All settings, the Wi-Fi state, the time, the signal strength and the free memory in one line. Never a password |
| `u <size> <crc>` | Slave update. Used by `bus_update.py` |

## Build and flash

| Env | Board |
| --- | --- |
| `esp32s3` | ESP32-S3 devkit with the module N16R8 (16 MB flash, 8 MB PSRAM) |
| `esp32dev` | Classic ESP32 dev board |
| `native` | Unit tests on the PC |

```
pio run -d software/master -e esp32s3 -t upload    # build and flash
pio test -d software/master -e native              # unit tests on the PC
```

The same binary works on any array: the layout is a setting, not a build option. The two dev boards use an RS485 breakout. The pins are in `board.h`.

## Update over Wi-Fi

After the first flash over USB, the master takes new firmware over Wi-Fi:

```
pio run -d software/master -e esp32dev_ota -t upload    # or esp32s3_ota
```

The upload needs the clock's own password, the one of the access point. Put it into `software/master/ota_password.ini`. Git ignores this file:

```
[ota]
password = <the clock's password>
```

The PC sends the image to the clock's web server. The master writes it into the unused one of its two firmware slots, checks it and restarts. If anything fails, the running firmware stays. Meanwhile all displays show "Updating master" and a progress bar.

A new firmware with broken Wi-Fi can't be updated this way any more. Then USB is the rescue.
