#pragma once
#include "protocol.h"   // protocol::ClockInitData, protocol::ClockNodeData

// Only the names of the display and sprite classes are needed here.
// LGFX_Sprite is an alias in LovyanGFX, so its real class is named.
class LGFX;
namespace lgfx { inline namespace v1 { class LGFX_Sprite; } }
using LGFX_Sprite = lgfx::v1::LGFX_Sprite;

// Draws the clock hands (core 1): two, and a third that closes a digit. Called by renderer only.
//
// Every frame the hands are drawn into a full-screen buffer, and only the boxes
// around them (old and new position) are sent to the display. That keeps 60 FPS.
// A full push takes ~25 ms, longer than one frame.
//
// Fading: a level below 255 mixes the hand's color with the background.
//
// The buffer (115 KB) is allocated once at boot and shared with widget_view:
// a new allocation per mode switch could fail on split-up RAM.

namespace clock_face {

// Once, from renderer::begin(). Borrows the display and the frame buffer.
// The buffer is shared with widget_view: a full push clears all of it first.
void begin(LGFX& display, LGFX_Sprite& frame);

// New look from CLOCK_INIT. Lengths are clamped to
// at most 100 %, thicknesses to 1..40 px. The next draw() sends the full screen,
// or only the hands if nothing but their colors changed.
void configure(const protocol::ClockInitData& init);

// The glass shows something else (another screen, a rotation). The next
// draw() sends the full screen instead of only the boxes around the hands.
void forceFullRedraw();

// Turns the hands to their angles, at their levels, and sends what changed.
// Angles in 0.1 degree, clockwise from 12 o'clock.
void draw(const protocol::ClockNodeData& node);

}  // namespace clock_face
