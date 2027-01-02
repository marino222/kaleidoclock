#pragma once
#include <stdint.h>

// A rectangle of screen pixels. Empty while w or h is 0.
// Header only: used by widget_view and ring.
namespace geometry {

struct Box {
    int16_t x = 0, y = 0, w = 0, h = 0;
    bool empty() const { return w <= 0 || h <= 0; }
};

// The smallest box around both. An empty box adds nothing.
inline Box unite(const Box& a, const Box& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    const int16_t x0 = a.x < b.x ? a.x : b.x;
    const int16_t y0 = a.y < b.y ? a.y : b.y;
    const int16_t x1 = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w;   // right edge, exclusive
    const int16_t y1 = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
    return Box{x0, y0, int16_t(x1 - x0), int16_t(y1 - y0)};
}

// Cuts off whatever lies outside a w x h screen.
inline Box clampTo(Box b, int16_t w, int16_t h) {
    if (b.x < 0) { b.w += b.x; b.x = 0; }
    if (b.y < 0) { b.h += b.y; b.y = 0; }
    if (b.x + b.w > w) b.w = w - b.x;
    if (b.y + b.h > h) b.h = h - b.y;
    return b;
}

// True if the two share at least one pixel.
inline bool intersects(const Box& a, const Box& b) {
    return !a.empty() && !b.empty() &&
           a.x < b.x + b.w && b.x < a.x + a.w &&
           a.y < b.y + b.h && b.y < a.y + a.h;
}

}  // namespace geometry
