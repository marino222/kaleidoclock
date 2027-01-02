#include "clock_face.h"       // own interface

#include "LGFX_Config.hpp"    // LGFX, LGFX_Sprite
#include <algorithm>          // std::min, std::max
#include <cmath>              // floorf, ceilf, sinf, cosf
#include <cstring>            // memcmp

namespace clock_face {

namespace {

LGFX*       screen = nullptr;   // the display, set by begin()
LGFX_Sprite* frame = nullptr;   // full-screen buffer, borrowed from renderer: drawn into, then sent in parts
float       cx     = 0;         // centre of the face, measured from the screen's edge:
float       cy     = 0;         // 120.0 on the 240 px panel, between pixel 119 and 120
int16_t     radius = 0;         // 120 on the 240 x 240 panel

// A rectangle on the screen, by its corners. Empty until something is added.
struct Bounds {
    int16_t minX = INT16_MAX, minY = INT16_MAX;
    int16_t maxX = INT16_MIN, maxY = INT16_MIN;

    bool    valid()  const { return maxX >= minX && maxY >= minY; }
    int16_t width()  const { return valid() ? int16_t(maxX - minX + 1) : 0; }
    int16_t height() const { return valid() ? int16_t(maxY - minY + 1) : 0; }
    int32_t area()   const { return int32_t(width()) * height(); }

    // Grows to include the point. Rounds outwards, so no part of a pixel is cut off.
    void add(float x, float y) {
        minX = std::min<int16_t>(minX, int16_t(floorf(x)));
        minY = std::min<int16_t>(minY, int16_t(floorf(y)));
        maxX = std::max<int16_t>(maxX, int16_t(ceilf(x)));
        maxY = std::max<int16_t>(maxY, int16_t(ceilf(y)));
    }

    // Grows to also cover `o`.
    void unite(const Bounds& o) {
        if (!o.valid()) return;
        minX = std::min(minX, o.minX);  minY = std::min(minY, o.minY);
        maxX = std::max(maxX, o.maxX);  maxY = std::max(maxY, o.maxY);
    }

    // Grows by p pixels on every side.
    void pad(int16_t p) {
        if (!valid()) return;
        minX -= p;  minY -= p;  maxX += p;  maxY += p;
    }

    // Cuts off whatever lies outside a w x h screen.
    void clampTo(int16_t w, int16_t h) {
        minX = std::max<int16_t>(minX, 0);
        minY = std::max<int16_t>(minY, 0);
        maxX = std::min<int16_t>(maxX, int16_t(w - 1));
        maxY = std::min<int16_t>(maxY, int16_t(h - 1));
    }
};

// One hand: a bar with round ends, from the centre of the face to the tip.
struct Hand {
    int16_t  length    = 0;     // px, from the centre to the middle of the round tip
    uint8_t  thickness = 1;     // px
    uint16_t color     = 0;     // at level 255
    uint8_t  level     = 255;   // how visible, 0..255
    Bounds   last;              // where the hand was in the previous frame, to erase it
    uint16_t lastAngle = 0;     // and its angle and level
    uint8_t  lastLevel = 0;
};

Hand     hand1;
Hand     hand2;
Hand     hand3;                 // closes a digit. Looks like hand 1
uint16_t bgColor  = TFT_BLACK;  // from CLOCK_INIT
bool     twins    = false;      // hands 1 and 2 look the same (configure())
bool     fullPush = true;       // next draw() sends the full screen (forceFullRedraw())
bool     recolored = false;     // next draw() sends the hands also where they stand still (configure())
protocol::ClockInitData known{};   // the current look, as it arrived

constexpr uint8_t MAX_LENGTH_PCT = 100;   // a hand never reaches past the face
constexpr uint8_t MAX_THICKNESS  = 40;    // px

// Mixes two RGB565 colours. level 0 = all `from`, 255 = all `to`.
uint16_t mix(uint16_t from, uint16_t to, uint8_t level) {
    const auto part = [&](int shift, int mask) {
        const int a = (from >> shift) & mask;
        const int b = (to   >> shift) & mask;
        return uint16_t((a * (255 - level) + b * level + 127) / 255) << shift;
    };
    return part(11, 0x1F) | part(5, 0x3F) | part(0, 0x1F);
}

// Takes over a new look. Too large or too small values are clamped.
void configureHand(Hand& h, uint8_t lengthPct, uint8_t thickness, uint16_t color) {
    h.length    = radius * std::min(lengthPct, MAX_LENGTH_PCT) / 100;
    h.thickness = std::max<uint8_t>(1, std::min(thickness, MAX_THICKNESS));
    h.color     = color;
}

// ---- Per frame ----

constexpr float DEG_PER_DECIDEG = 0.1f;   // the protocol sends 0.1 degree steps

// The direction from the centre to the tip.
struct Direction { float x, y; };

Direction directionOf(uint16_t angle) {
    const float rad = angle * DEG_PER_DECIDEG * DEG_TO_RAD;
    return {sinf(rad), -cosf(rad)};
}

// The box a hand covers at `angle`. Empty for an invisible hand.
Bounds boundsFor(const Hand& h, uint16_t angle) {
    if (h.level == 0) return Bounds{};
    const Direction d = directionOf(angle);
    Bounds b;
    b.add(cx, cy);
    b.add(cx + d.x * h.length, cy + d.y * h.length);
    b.pad(h.thickness / 2 + 2);   // half the width, rounded up, and the smooth edge
    return b;
}

// Draws the hand into the frame buffer, pixel by pixel.
//
// Every pixel of the box gets two numbers: how far along the hand it lies, and
// how far beside its middle line. Both change by the same step from one pixel to
// the next, so a row needs only additions. Edge pixels are mixed with what lies
// underneath, which makes the edge smooth.
//
// Not with pushRotateZoomWithAA() of LovyanGFX: turning a small image took 8 ms
// per hand, and a frame has 16.7 ms.
//
// Fixed point: Q16 = 1/65536 px, Q8 = 1/256 px. The RP2040 has no float unit.
void drawHand(const Hand& h, uint16_t angle) {
    Bounds box = boundsFor(h, angle);
    box.clampTo(frame->width(), frame->height());
    if (!box.valid()) return;

    const Direction d      = directionOf(angle);
    const float     half   = h.thickness / 2.0f;
    const int32_t   length = int32_t(h.length) << 16;
    const int32_t   reach  = int32_t((half + 1) * 65536);           // beyond this: nothing to draw
    const int32_t   half2  = int32_t(half * half * 65536);          // squared distances: px * px in Q16
    const int32_t   full2  = half > 1 ? int32_t((half - 1) * (half - 1) * 65536) : -1;   // inside this: full color
    const int32_t   stepAlong  = int32_t(d.x * 65536);
    const int32_t   stepBeside = int32_t(d.y * 65536);
    const uint16_t  color = mix(bgColor, h.color, h.level);
    const uint16_t  solid = __builtin_bswap16(color);               // the buffer holds the bytes swapped

    uint16_t* const pixels = static_cast<uint16_t*>(frame->getBuffer());
    for (int16_t y = box.minY; y <= box.maxY; y++) {
        const float px = box.minX + 0.5f - cx;                      // the middle of the row's first pixel
        const float py = y + 0.5f - cy;
        int32_t   along  = int32_t((px * d.x + py * d.y) * 65536);
        int32_t   beside = int32_t((px * d.y - py * d.x) * 65536);
        uint16_t* p      = pixels + y * frame->width() + box.minX;
        int32_t   left   = box.width();                             // pixels to go in this row

        // Jump to where the row meets the hand. Most of the box lies beside it.
        if (stepBeside != 0) {
            const int32_t skip = ((stepBeside > 0 ? -reach : reach) - beside) / stepBeside;
            if (skip >= left) continue;
            if (skip > 0) {
                p += skip;  left -= skip;  along += skip * stepAlong;  beside += skip * stepBeside;
            }
        }

        for (; left > 0; left--, p++, along += stepAlong, beside += stepBeside) {
            if (beside > reach || beside < -reach) {
                if ((beside > 0) == (stepBeside > 0)) break;        // past the hand: row done
                continue;                                           // one pixel before it
            }
            const int32_t past = along < 0 ? -along : along > length ? along - length : 0;   // beyond an end
            if (past > reach) continue;

            const int32_t a = beside >> 8, b = past >> 8;           // Q8, so the squares are Q16
            const int32_t dist2 = a * a + b * b;
            if (dist2 <= full2) { *p = solid; continue; }

            // Distance to the edge, without a square root: close to the edge,
            // half - dist is (half^2 - dist^2) / (2 * half). Half a pixel each side.
            const int32_t cover = ((half2 - dist2) / h.thickness + 32768) >> 8;   // 0..256
            if (cover <= 0) continue;
            *p = cover >= 255 ? solid
                              : __builtin_bswap16(mix(__builtin_bswap16(*p), color, uint8_t(cover)));
        }
    }
}

// Erases one box of the frame buffer back to the background.
void restoreRegion(Bounds b) {
    b.clampTo(frame->width(), frame->height());
    if (!b.valid()) return;
    frame->fillRect(b.minX, b.minY, b.width(), b.height(), bgColor);
}

// Sends one box of the frame buffer to the display.
void pushRegion(Bounds b) {
    b.clampTo(frame->width(), frame->height());
    if (!b.valid()) return;
    screen->setClipRect(b.minX, b.minY, b.width(), b.height());   // only this box is sent
    frame->pushSprite(screen, 0, 0);
    screen->clearClipRect();
}

// What the glass needs for one hand: the old box + the new box, so neither the
// trail nor the new position is missed. Empty if the hand looks as before.
Bounds changedBox(const Hand& h, uint16_t angle, const Bounds& now) {
    if (angle == h.lastAngle && h.level == h.lastLevel && !recolored) return Bounds{};
    Bounds b = now;
    b.unite(h.last);
    return b;
}

// Sends the boxes. Two that overlap a lot go out as one: cheaper than sending
// the shared part twice.
void pushBoxes(Bounds* boxes, uint8_t count) {
    for (uint8_t i = 0; i < count; i++) {
        for (uint8_t j = i + 1; j < count; j++) {
            if (!boxes[i].valid() || !boxes[j].valid()) continue;
            Bounds both = boxes[i];
            both.unite(boxes[j]);
            if (both.area() > boxes[i].area() + boxes[j].area()) continue;
            boxes[j] = both;         // compared with the later ones again
            boxes[i] = Bounds{};
        }
    }
    for (uint8_t i = 0; i < count; i++) pushRegion(boxes[i]);
}

void remember(Hand& h, uint16_t angle, const Bounds& now) {
    h.last      = now;
    h.lastAngle = angle;
    h.lastLevel = h.level;
}

}  // namespace

void begin(LGFX& display, LGFX_Sprite& buffer) {
    screen = &display;
    frame  = &buffer;
    cx     = display.width()  / 2.0f;
    cy     = display.height() / 2.0f;
    radius = display.width()  / 2;
}

void configure(const protocol::ClockInitData& init) {
    bgColor = init.bgColor;
    configureHand(hand1, init.hand1LengthPct, init.hand1Thickness, init.hand1Color);
    configureHand(hand2, init.hand2LengthPct, init.hand2Thickness, init.hand2Color);
    configureHand(hand3, init.hand1LengthPct, init.hand1Thickness, init.hand1Color);
    twins = init.hand1Color == init.hand2Color && init.hand1LengthPct == init.hand2LengthPct &&
            init.hand1Thickness == init.hand2Thickness;
    // Only other colors of the hands: no full screen, which takes longer than a
    // frame. The master changes them while the hands move.
    protocol::ClockInitData before = known;
    before.hand1Color = init.hand1Color;
    before.hand2Color = init.hand2Color;
    if (memcmp(&before, &init, sizeof(init)) == 0) recolored = true;
    else                                           forceFullRedraw();   // e.g. the background, everywhere
    known = init;
}

void forceFullRedraw() {
    fullPush = true;
}

void draw(const protocol::ClockNodeData& node) {
    hand1.level = node.level12;
    hand2.level = node.level12;
    hand3.level = node.level3;
    const Bounds new1 = boundsFor(hand1, node.angle1DeciDeg);
    const Bounds new2 = boundsFor(hand2, node.angle2DeciDeg);
    const Bounds new3 = boundsFor(hand3, node.angle3DeciDeg);

    // 1. Erase the old hands, in the buffer only. The glass does not see it.
    //    Full push: the buffer may still hold hands from before forceFullRedraw(),
    //    so all of it is cleared.
    if (fullPush) {
        frame->fillScreen(bgColor);
    } else {
        restoreRegion(hand1.last);
        restoreRegion(hand2.last);
        restoreRegion(hand3.last);
    }

    // 2. Draw all hands at their new angle. All, always: erasing one hand's box
    //    may have cut into another. Hand 3 first: it lies under the other two.
    drawHand(hand3, node.angle3DeciDeg);
    drawHand(hand1, node.angle1DeciDeg);
    const bool covered = twins && node.angle1DeciDeg == node.angle2DeciDeg;   // exactly under hand 1
    if (!covered) drawHand(hand2, node.angle2DeciDeg);

    // 3. Send only what changed.
    screen->startWrite();                  // one SPI transaction for everything
    if (fullPush) {
        frame->pushSprite(screen, 0, 0);
    } else {
        Bounds boxes[] = {changedBox(hand1, node.angle1DeciDeg, new1),
                          changedBox(hand2, node.angle2DeciDeg, new2),
                          changedBox(hand3, node.angle3DeciDeg, new3)};
        pushBoxes(boxes, 3);
    }
    screen->endWrite();

    remember(hand1, node.angle1DeciDeg, new1);
    remember(hand2, node.angle2DeciDeg, new2);
    remember(hand3, node.angle3DeciDeg, new3);
    fullPush  = false;
    recolored = false;
}

}  // namespace clock_face
