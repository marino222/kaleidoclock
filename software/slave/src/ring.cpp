#include "ring.h"     // own interface

#include <math.h>     // sinf, cosf, floorf, ceilf

namespace ring {

namespace {

constexpr int32_t TURN = 3600;                          // 0.1 degree
constexpr float   RAD_PER_DECIDEG = 3.14159265f / 1800.0f;

int16_t thicknessOf(const Shape& s) { return s.thickness < s.radius ? s.thickness : s.radius; }

// The point at `angle` on a circle of radius r around the centre of the screen's axes.
struct Point { float x, y; };

Point pointAt(uint16_t angle, float r) {
    const float rad = angle * RAD_PER_DECIDEG;
    return {r * sinf(rad), -r * cosf(rad)};
}

// Mixes `color` into the pixel already there. cover: 0 = none, 256 = all.
uint16_t blend(uint16_t under, uint16_t color, int32_t cover) {
    const auto part = [&](int shift, int mask) {
        const int32_t a = (under >> shift) & mask;
        const int32_t b = (color >> shift) & mask;
        return uint16_t((a * (256 - cover) + b * cover + 128) >> 8) << shift;
    };
    return part(11, 0x1F) | part(5, 0x3F) | part(0, 0x1F);
}

// The box around one piece of the ring: from `start`, `span` clockwise.
geometry::Box pieceBox(const Shape& s, uint16_t start, uint16_t span) {
    const float t      = thicknessOf(s);
    const float middle = s.radius - t / 2;
    const float pad    = t / 2 + 2;                     // the round end and the smooth edge

    Point lo = pointAt(start, middle), hi = lo;
    const auto add = [&](uint16_t angle) {
        const Point p = pointAt(angle, middle);
        if (p.x < lo.x) lo.x = p.x;
        if (p.y < lo.y) lo.y = p.y;
        if (p.x > hi.x) hi.x = p.x;
        if (p.y > hi.y) hi.y = p.y;
    };
    add(uint16_t((start + span) % TURN));
    // The circle reaches furthest at 0, 90, 180 and 270 degrees.
    for (uint16_t q = 0; q < TURN; q += TURN / 4) {
        if ((q - start + TURN) % TURN <= span) add(q);
    }

    const int16_t x0 = int16_t(floorf(s.cx + lo.x - pad)), y0 = int16_t(floorf(s.cy + lo.y - pad));
    const int16_t x1 = int16_t(ceilf(s.cx + hi.x + pad)),  y1 = int16_t(ceilf(s.cy + hi.y + pad));
    return geometry::Box{x0, y0, int16_t(x1 - x0), int16_t(y1 - y0)};
}

// Cuts the strip into pieces and appends their boxes.
void addStrip(const Shape& s, int32_t start, int32_t span, geometry::Box* out, uint8_t& count) {
    start = (start + TURN) % TURN;
    while (span > 0) {
        const int32_t piece = span < PIECE_DECIDEG ? span : PIECE_DECIDEG;
        out[count++] = pieceBox(s, uint16_t(start), uint16_t(piece));
        start = (start + piece) % TURN;
        span -= piece;
    }
}

// The short way from one angle to the other: -1799..1800.
int32_t step(uint16_t from, uint16_t to) {
    const int32_t d = (to - from + TURN) % TURN;
    return d > TURN / 2 ? d - TURN : d;
}

}  // namespace

geometry::Box bounds(const Shape& s) {
    if (s.radius <= 0 || s.thickness <= 0) return geometry::Box{};
    const int16_t r = s.radius + 1;
    return geometry::Box{int16_t(s.cx - r), int16_t(s.cy - r), int16_t(2 * r), int16_t(2 * r)};
}

uint8_t changedBoxes(const Shape& s, const Arc& from, const Arc& to, geometry::Box* out) {
    uint8_t count = 0;
    if (from == to || s.radius <= 0 || s.thickness <= 0) return count;

    const int32_t head  = step(from.head, to.head);
    const int32_t tail  = step(from.tail, to.tail);
    const int32_t sweep = (from.head - from.tail + TURN) % TURN + head - tail;

    // Outside 0..359.9 degrees one end has passed the other (or the ring jumps
    // by more than half a turn): lit and dark swap places all around.
    if (sweep < 0 || sweep >= TURN) {
        addStrip(s, 0, TURN, out, count);
        return count;
    }
    addStrip(s, head >= 0 ? from.head : to.head, head >= 0 ? head : -head, out, count);
    addStrip(s, tail >= 0 ? from.tail : to.tail, tail >= 0 ? tail : -tail, out, count);
    return count;
}

// Every pixel gets its coverage 0..256.
//
//   Where the pixel lies            What counts
//   Between tail and head           its distance from the centre (outer and inner edge)
//   Outside                         its distance to the nearer end: the round cap
//
// No square root and no angle: both tests work on squares and cross products.
// Near an edge, radius - distance is (radius^2 - distance^2) / (2 * radius).
void paint(uint16_t* pixels, int16_t stride, const Shape& s, const Arc& a, uint16_t color,
           const geometry::Box& clip) {
    const geometry::Box all = bounds(s);
    if (all.empty() || !geometry::intersects(all, clip)) return;

    const int32_t outer = s.radius;
    const int32_t t     = thicknessOf(s);
    const int32_t inner = outer - t;

    // Distances from the centre in half pixels: pixel centres are then whole numbers.
    const int32_t outer2 = 4 * outer * outer;
    const int32_t inner2 = 4 * inner * inner;
    const int32_t beyond = (2 * outer + 1) * (2 * outer + 1);                 // nothing outside
    const int32_t hole   = inner > 0 ? (2 * inner - 1) * (2 * inner - 1) : 0; // nothing inside

    const int32_t sweep = (a.head - a.tail + TURN) % TURN;

    // Directions of the two ends in Q14, their cap centres in Q4 pixels.
    const Point   d0 = pointAt(a.tail, 16384), d1 = pointAt(a.head, 16384);
    const int32_t x0 = int32_t(lroundf(d0.x)), y0 = int32_t(lroundf(d0.y));
    const int32_t x1 = int32_t(lroundf(d1.x)), y1 = int32_t(lroundf(d1.y));
    const float   middle = (outer - t / 2.0f) * 16 / 16384;                   // Q14 direction -> Q4 px
    const int32_t cap0x = int32_t(lroundf(d0.x * middle)), cap0y = int32_t(lroundf(d0.y * middle));
    const int32_t cap1x = int32_t(lroundf(d1.x * middle)), cap1y = int32_t(lroundf(d1.y * middle));
    const int32_t half2 = 64 * t * t;                                         // (t/2)^2 in Q8
    const int32_t reach = 8 * t + 16;                                         // t/2 + 1 px in Q4

    const uint16_t solid = __builtin_bswap16(color);

    // The part of the clip box the ring can touch.
    const int16_t left   = clip.x > all.x ? clip.x : all.x;
    const int16_t top    = clip.y > all.y ? clip.y : all.y;
    const int16_t right  = clip.x + clip.w < all.x + all.w ? clip.x + clip.w : all.x + all.w;
    const int16_t bottom = clip.y + clip.h < all.y + all.h ? clip.y + clip.h : all.y + all.h;

    for (int16_t y = top; y < bottom; y++) {
        const int32_t py = 2 * (y - s.cy) + 1;
        uint16_t* const row = pixels + y * stride;
        for (int16_t x = left; x < right; x++) {
            const int32_t px = 2 * (x - s.cx) + 1;
            const int32_t q  = px * px + py * py;
            if (q > beyond) {
                if (px > 0) break;                      // right of the ring: row done
                continue;
            }
            if (q < hole) {
                if (px < 0) x = int16_t(s.cx - (x - s.cx) - 2);   // jump to the mirrored pixel
                continue;
            }

            const bool afterTail  = x0 * py - y0 * px >= 0;
            const bool beforeHead = px * y1 - py * x1 >= 0;
            const bool between    = sweep != 0 && (sweep <= TURN / 2 ? afterTail && beforeHead
                                                                     : afterTail || beforeHead);
            int32_t cover = 256;
            if (between) {
                const int32_t out = outer2 - q;         // 4 * (R^2 - r^2)
                if (out < 4 * outer) cover = out * 32 / outer + 128;
                const int32_t in = q - inner2;
                if (inner > 0 && in < 4 * inner) {
                    const int32_t c = in * 32 / inner + 128;
                    if (c < cover) cover = c;
                }
            } else {
                // Squared distance to the nearer cap centre, if one is close.
                const int32_t qx = px * 8, qy = py * 8; // Q4 pixels
                int32_t best = INT32_MAX;
                const auto near = [&](int32_t capx, int32_t capy) {
                    const int32_t dx = qx - capx, dy = qy - capy;
                    if (dx > reach || dx < -reach || dy > reach || dy < -reach) return;
                    const int32_t d2 = dx * dx + dy * dy;
                    if (d2 < best) best = d2;
                };
                near(cap0x, cap0y);
                near(cap1x, cap1y);
                if (best == INT32_MAX) continue;
                cover = (half2 - best) / t + 128;
            }

            if (cover <= 0) continue;
            row[x] = cover >= 256 ? solid
                                  : __builtin_bswap16(blend(__builtin_bswap16(row[x]), color, cover));
        }
    }
}

}  // namespace ring
