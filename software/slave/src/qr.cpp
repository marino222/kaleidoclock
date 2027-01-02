#include "qr.h"       // own interface

#include <string.h>   // memcpy

namespace qr {

uint8_t collectText(const protocol::WidgetInitData& form, const mailbox::ElementContent content[],
                    uint8_t index, char* out) {
    const unsigned end = index + 1u + form.elements[index].params[1];   // one past the last part
    out[0] = '\0';
    if (end > form.elementCount) return 0;

    size_t len = 0;
    for (unsigned i = index; i < end; i++) {
        const uint8_t part = content[i].len;
        if (part == 0 || len + part > protocol::MAX_QR_TEXT) {
            out[0] = '\0';
            return 0;
        }
        memcpy(out + len, content[i].data, part);
        len += part;
    }
    out[len] = '\0';
    return uint8_t(len);
}

uint8_t addOwners(const protocol::WidgetInitData& form, uint8_t changed) {
    for (uint8_t i = 0; i < form.elementCount; i++) {
        if (form.elements[i].type != protocol::ELEMENT_QR) continue;
        for (unsigned j = i; j <= i + unsigned(form.elements[i].params[1]) && j < form.elementCount; j++) {
            if (changed & (1u << j)) changed |= uint8_t(1u << i);
        }
    }
    return changed;
}

geometry::Box place(int16_t x, int16_t y, uint8_t modules, uint8_t pixelsPerModule,
                    int16_t diameter) {
    const int32_t side = int32_t(modules + 2 * MARGIN_MODULES) * pixelsPerModule;
    if (modules == 0 || pixelsPerModule == 0 || side > diameter) return geometry::Box{};

    const int32_t r    = diameter / 2;
    const int32_t left = x - side / 2, top = y - side / 2;
    // The corner furthest from the centre of the display decides.
    const int32_t a = r - left, b = left + side - r, c = r - top, d = top + side - r;
    const int32_t farX = a > b ? a : b;
    const int32_t farY = c > d ? c : d;
    if (farX * farX + farY * farY > r * r) return geometry::Box{};

    return geometry::Box{int16_t(left), int16_t(top), int16_t(side), int16_t(side)};
}

}  // namespace qr
