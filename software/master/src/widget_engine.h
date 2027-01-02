#pragma once
#include "mailbox.h"

// Widget mode: builds the widget of one node. Core 0.
//
// Writes WIDGET_INIT (the form) and the element texts into the mailbox.
// The slave only draws elements; what a widget means is decided here.
//
// The widgets so far, white on black (qr: black on white):
//   text     one text in the middle
//   titled   a small grey title with a value below it
//   progress two lines of text, a bar and the percent
//   login    two titles, each with its value
//   ring     a turning arc around the edge: the clock is starting
//   qr       a QR code
//   dark     nothing
// The font of `text` follows the length, so a short text is as big as possible:
//   up to 4 characters   FONT_HUGE      up to 10   FONT_MEDIUM
//   up to 6              FONT_LARGE     more       FONT_SMALL
// A new text in the same font class changes only the element's content: the
// slave redraws that element, not the whole screen.

namespace widget_engine {

// Shows `text` (UTF-8, ends with 0) on the node at `pos`.
// False if pos is outside the grid or the text is longer than
// protocol::MAX_WIDGET_DATA bytes (a degree sign or an umlaut counts 2).
bool text(mailbox::GridPos pos, const char* text);

// Shows `value` with the small `title` above it. The value always has
// FONT_MEDIUM, about 225 px are free: any IP address fits. False as in text().
bool titled(mailbox::GridPos pos, const char* title, const char* value);

// Shows a progress bar, in the same layout as the slave's own update screen.
// Call again with another percent: the slave redraws only the bar and the number.
bool progress(mailbox::GridPos pos, const char* line1, const char* line2, uint8_t percent);

// Two times title and value, one below the other. False as in text().
bool login(mailbox::GridPos pos, const char* title1, const char* value1, const char* title2, const char* value2);

// An arc around the edge, from hand 2 to hand 1. clock_engine turns it.
bool ring(mailbox::GridPos pos);

// A QR code with `text`, up to protocol::MAX_QR_TEXT bytes, that a phone reads.
bool qr(mailbox::GridPos pos, const char* text);

bool dark(mailbox::GridPos pos);

}  // namespace widget_engine
