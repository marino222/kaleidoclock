#pragma once
#include "mailbox.h"

// Widget mode: builds the widget of one node. Core 0.
//
// Writes WIDGET_INIT (the form) and the element texts into the mailbox.
// The slave only draws elements; what a widget means is decided here.
//
// Three widgets so far, all white on black:
//   text     one text in the middle
//   titled   a small grey title with a value below it
//   progress two lines of text, a bar and the percent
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

}  // namespace widget_engine
