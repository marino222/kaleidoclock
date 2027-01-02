#include "widget_engine.h"

#include <stdio.h>
#include <string.h>
#include "settings.h"

namespace widget_engine {

namespace {

constexpr uint16_t WHITE  = 0xFFFF;   // RGB565
constexpr uint16_t BLACK  = 0x0000;
constexpr uint16_t GREY   = 0x9CD3;
constexpr uint8_t  CENTRE = 120;      // middle of the 240 x 240 display, after rotation

// titled: the value stays near the middle, where the round display is widest.
constexpr uint8_t TITLE_Y = 88;
constexpr uint8_t VALUE_Y = 125;

// progress: the same places as on the slave's update screen (status_view.cpp).
constexpr uint8_t LINE_1_Y   = 64;
constexpr uint8_t LINE_2_Y   = 94;
constexpr uint8_t BAR_Y      = 134;   // centre of the bar
constexpr uint8_t BAR_WIDTH  = 140;
constexpr uint8_t BAR_HEIGHT = 16;
constexpr uint8_t PERCENT_Y  = 164;

// login: title and value, twice.
constexpr uint8_t LOGIN_Y[4] = {60, 86, 130, 156};

// ring: just inside the edge of the display.
constexpr uint8_t RING_RADIUS = 112;
constexpr uint8_t RING_WIDTH  = 7;

// qr: as big as the round display allows for up to 53 characters (29 modules).
constexpr uint8_t QR_MODULE = 5;

// Characters, not bytes: a UTF-8 continuation byte (10xxxxxx) belongs to the
// character before it. "22°C" is 5 bytes but 4 characters.
size_t charCount(const char* text) {
    size_t n = 0;
    for (; *text != '\0'; text++) {
        if ((uint8_t(*text) & 0xC0) != 0x80) n++;
    }
    return n;
}

// As big as possible for the length (header table).
uint8_t fontFor(size_t chars) {
    if (chars <= 4)  return protocol::FONT_HUGE;
    if (chars <= 6)  return protocol::FONT_LARGE;
    if (chars <= 10) return protocol::FONT_MEDIUM;
    return protocol::FONT_SMALL;
}

protocol::WidgetElement centred(uint8_t y, uint16_t color, uint8_t font) {
    return {protocol::ELEMENT_TEXT, CENTRE, y, color, {font, protocol::ALIGN_MIDDLE_CENTER}};
}

void setContent(mailbox::GridPos pos, uint8_t element, const char* text) {
    mailbox::setElementContent(pos, element, reinterpret_cast<const uint8_t*>(text), uint8_t(strlen(text)));
}

}  // namespace

bool text(mailbox::GridPos pos, const char* text) {
    if (!settings::onGrid(pos) || strlen(text) > protocol::MAX_WIDGET_DATA) return false;

    // The form. The same form as before keeps the slave's screen: only the
    // content below changes. A new font class is a new form: full redraw.
    protocol::WidgetInitData init{};
    init.bgColor      = BLACK;
    init.elementCount = 1;
    init.elements[0]  = centred(CENTRE, WHITE, fontFor(charCount(text)));
    mailbox::setWidgetInit(pos, init);
    setContent(pos, 0, text);
    return true;
}

bool titled(mailbox::GridPos pos, const char* title, const char* value) {
    if (!settings::onGrid(pos) || strlen(title) > protocol::MAX_WIDGET_DATA ||
        strlen(value) > protocol::MAX_WIDGET_DATA) return false;

    protocol::WidgetInitData init{};
    init.bgColor      = BLACK;
    init.elementCount = 2;
    init.elements[0]  = centred(TITLE_Y, GREY, protocol::FONT_SMALL);
    init.elements[1]  = centred(VALUE_Y, WHITE, protocol::FONT_MEDIUM);
    mailbox::setWidgetInit(pos, init);
    setContent(pos, 0, title);
    setContent(pos, 1, value);
    return true;
}

bool progress(mailbox::GridPos pos, const char* line1, const char* line2, uint8_t percent) {
    if (!settings::onGrid(pos) || strlen(line1) > protocol::MAX_WIDGET_DATA ||
        strlen(line2) > protocol::MAX_WIDGET_DATA) return false;

    protocol::WidgetInitData init{};
    init.bgColor      = BLACK;
    init.elementCount = 4;
    init.elements[0]  = centred(LINE_1_Y, WHITE, protocol::FONT_MEDIUM);
    init.elements[1]  = centred(LINE_2_Y, WHITE, protocol::FONT_MEDIUM);
    init.elements[2]  = {protocol::ELEMENT_BAR, CENTRE, BAR_Y, WHITE, {BAR_WIDTH, BAR_HEIGHT}};
    init.elements[3]  = centred(PERCENT_Y, GREY, protocol::FONT_SMALL);
    mailbox::setWidgetInit(pos, init);

    char number[8];
    snprintf(number, sizeof(number), "%u %%", percent);
    setContent(pos, 0, line1);
    setContent(pos, 1, line2);
    mailbox::setElementContent(pos, 2, &percent, 1);
    setContent(pos, 3, number);
    return true;
}

bool login(mailbox::GridPos pos, const char* title1, const char* value1, const char* title2, const char* value2) {
    const char* texts[4] = {title1, value1, title2, value2};
    if (!settings::onGrid(pos)) return false;
    for (const char* t : texts) {
        if (strlen(t) > protocol::MAX_WIDGET_DATA) return false;
    }
    protocol::WidgetInitData init{};
    init.bgColor      = BLACK;
    init.elementCount = 4;
    for (uint8_t i = 0; i < 4; i++) {
        init.elements[i] = i % 2 == 0 ? centred(LOGIN_Y[i], GREY, protocol::FONT_SMALL)
                                      : centred(LOGIN_Y[i], WHITE, protocol::FONT_MEDIUM);
    }
    mailbox::setWidgetInit(pos, init);
    for (uint8_t i = 0; i < 4; i++) setContent(pos, i, texts[i]);
    return true;
}

bool ring(mailbox::GridPos pos) {
    if (!settings::onGrid(pos)) return false;
    protocol::WidgetInitData init{};
    init.bgColor      = BLACK;
    init.elementCount = 1;
    init.elements[0]  = {protocol::ELEMENT_RING, CENTRE, CENTRE, WHITE, {RING_RADIUS, RING_WIDTH}};
    mailbox::setWidgetInit(pos, init);
    return true;
}

bool qr(mailbox::GridPos pos, const char* text) {
    const size_t length = strlen(text);
    if (!settings::onGrid(pos) || length == 0 || length > protocol::MAX_QR_TEXT) return false;
    const bool twoParts = length > protocol::MAX_WIDGET_DATA;

    protocol::WidgetInitData init{};
    init.bgColor      = WHITE;
    init.elementCount = twoParts ? 2 : 1;
    init.elements[0]  = {protocol::ELEMENT_QR, CENTRE, CENTRE, BLACK, {QR_MODULE, uint8_t(twoParts ? 1 : 0)}};
    mailbox::setWidgetInit(pos, init);
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(text);
    const uint8_t  first = twoParts ? protocol::MAX_WIDGET_DATA : length;
    mailbox::setElementContent(pos, 0, bytes, first);
    if (twoParts) mailbox::setElementContent(pos, 1, bytes + first, uint8_t(length - first));
    return true;
}

bool dark(mailbox::GridPos pos) {
    if (!settings::onGrid(pos)) return false;
    mailbox::setWidgetInit(pos, protocol::WidgetInitData{});
    return true;
}

}  // namespace widget_engine
