#pragma once
#include <stdint.h>
#include "box.h"   // geometry::Box

// The arc of ELEMENT_RING: anti-aliased, with round ends, clockwise from its
// tail to its head. Pure pixel code without hardware, so it is tested on the PC.
//
// Not with LovyanGFX's smooth arc: it computes in float, and this chip has no
// float unit. Here a pixel costs a few integer operations.
//
// Angles in 0.1 degree, 0 = up, clockwise. Pixel (x, y) covers x..x+1, y..y+1.

namespace ring {

// Where the ring lies. From the element: (x, y), params[0], params[1].
struct Shape {
    int16_t cx = 0, cy = 0;     // centre
    int16_t radius = 0;         // to the outer edge, px
    int16_t thickness = 0;      // px. Larger than the radius counts as the radius
};

// Which part of the circle is lit. Equal: a round dot.
struct Arc {
    uint16_t tail = 0;          // angle 2 of CLOCK_UPDATE
    uint16_t head = 0;          // angle 1
};
inline bool operator==(const Arc& a, const Arc& b) { return a.tail == b.tail && a.head == b.head; }

// A strip is cut into pieces of at most this angle, so that the boxes stay small.
constexpr uint16_t PIECE_DECIDEG = 300;
// Enough for any change: two strips of at most 180 degrees, or one full circle.
constexpr uint8_t MAX_BOXES = 2 * 360 / 30;

// Every pixel any arc of this shape can touch. Empty if it draws nothing.
geometry::Box bounds(const Shape& s);

// Fills `out` (MAX_BOXES entries) with the boxes whose pixels differ between
// the two arcs, and returns their number. Normally one strip at the head and one
// at the tail. The whole circle if an end passed the other one. Boxes are not
// clipped to the screen.
uint8_t changedBoxes(const Shape& s, const Arc& from, const Arc& to, geometry::Box* out);

// Draws the arc over what is in `pixels` (RGB565, bytes swapped, `stride` pixels
// per row). Only pixels inside `clip` are touched. `clip` must lie inside the buffer.
void paint(uint16_t* pixels, int16_t stride, const Shape& s, const Arc& a, uint16_t color,
           const geometry::Box& clip);

}  // namespace ring
