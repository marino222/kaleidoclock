// The logic of the ring, the QR code and the start screen, without hardware.
#include <unity.h>
#include <string.h>
#include "ring.h"
#include "qr.h"
#include "start_screen.h"

void setUp(void)    {}
void tearDown(void) {}

// ---- Ring ----

constexpr int SIZE = 240;
static uint16_t before[SIZE * SIZE], after[SIZE * SIZE];
static const ring::Shape SHAPE{120, 120, 112, 8};
static const geometry::Box ALL{0, 0, SIZE, SIZE};

static void paintArc(uint16_t* buffer, const ring::Arc& arc) {
    memset(buffer, 0, SIZE * SIZE * 2);
    ring::paint(buffer, SIZE, SHAPE, arc, 0xFFFF, ALL);
}

// Pixel at `angle` (0, 90, 180, 270 degrees) on the middle of the ring.
static uint16_t at(const uint16_t* buffer, int angle) {
    const int x = angle == 90 ? 228 : angle == 270 ? 11 : 120;
    const int y = angle == 0 ? 11 : angle == 180 ? 228 : 120;
    return buffer[y * SIZE + x];
}

void test_ring_covers_the_arc_clockwise(void) {
    paintArc(before, ring::Arc{0, 1800});             // tail up, head down
    TEST_ASSERT_EQUAL_HEX16(0xFFFF, at(before, 90));
    TEST_ASSERT_EQUAL_HEX16(0x0000, at(before, 270));
    paintArc(before, ring::Arc{1800, 900});           // 270 degrees: only the bottom right is dark
    TEST_ASSERT_EQUAL_HEX16(0xFFFF, at(before, 270));
    TEST_ASSERT_EQUAL_HEX16(0x0000, before[196 * SIZE + 196]);  // 135 degrees
    paintArc(before, ring::Arc{900, 900});            // equal angles: a round dot
    TEST_ASSERT_EQUAL_HEX16(0xFFFF, at(before, 90));
    TEST_ASSERT_EQUAL_HEX16(0x0000, at(before, 180));
}

// Every pixel that differs between two arcs lies in one of the boxes.
static void checkBoxes(const ring::Arc& from, const ring::Arc& to, int32_t maxArea) {
    geometry::Box boxes[ring::MAX_BOXES];
    const uint8_t count = ring::changedBoxes(SHAPE, from, to, boxes);
    paintArc(before, from);
    paintArc(after, to);
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            if (before[y * SIZE + x] == after[y * SIZE + x]) continue;
            bool inside = false;
            for (uint8_t i = 0; i < count; i++) {
                inside = inside || geometry::intersects(boxes[i], geometry::Box{int16_t(x), int16_t(y), 1, 1});
            }
            TEST_ASSERT_TRUE(inside);
        }
    }
    int32_t area = 0;
    for (uint8_t i = 0; i < count; i++) area += int32_t(boxes[i].w) * boxes[i].h;
    TEST_ASSERT_LESS_OR_EQUAL_INT32(maxArea, area);
}

void test_ring_changed_boxes(void) {
    // One frame at 1 turn per second, all around, also over 0 degrees.
    for (uint16_t tail = 0; tail < 3600; tail += 60) {
        checkBoxes(ring::Arc{tail, uint16_t((tail + 3000) % 3600)},
                   ring::Arc{uint16_t((tail + 60) % 3600), uint16_t((tail + 3060) % 3600)}, 900);
    }
    checkBoxes(ring::Arc{100, 500}, ring::Arc{3500, 2200}, 60000);   // both ends, opposite ways
    checkBoxes(ring::Arc{0, 3590}, ring::Arc{0, 10}, 30000);         // full circle -> short arc
    checkBoxes(ring::Arc{0, 10}, ring::Arc{20, 10}, 30000);          // the tail passes the head
}

// ---- QR ----

static void set(mailbox::ElementContent& c, const char* text) {
    c.len = uint8_t(strlen(text));
    memcpy(c.data, text, c.len);
}

void test_qr_text_from_two_elements(void) {
    protocol::WidgetInitData form{};
    form.elementCount = 2;
    form.elements[0].type      = protocol::ELEMENT_QR;
    form.elements[0].params[1] = 1;
    mailbox::ElementContent content[protocol::MAX_WIDGET_ELEMENTS] = {};
    char text[protocol::MAX_QR_TEXT + 1];

    set(content[0], "WIFI:T:WPA;S:Kaleidoclock;P:abcd");
    TEST_ASSERT_EQUAL_UINT8(0, qr::collectText(form, content, 0, text));   // second part missing
    set(content[1], "2345xy;;");
    TEST_ASSERT_EQUAL_UINT8(40, qr::collectText(form, content, 0, text));
    TEST_ASSERT_EQUAL_STRING("WIFI:T:WPA;S:Kaleidoclock;P:abcd2345xy;;", text);

    TEST_ASSERT_EQUAL_HEX8(0x03, qr::addOwners(form, 0x02));   // part 1 changed -> redraw 0
    form.elementCount = 1;
    TEST_ASSERT_EQUAL_UINT8(0, qr::collectText(form, content, 0, text));   // part is not there
}

void test_qr_must_fit_the_round_display(void) {
    const geometry::Box b = qr::place(120, 120, 29, 5, 240);   // 165 px: corners inside the circle
    TEST_ASSERT_EQUAL_INT16(165, b.w);
    TEST_ASSERT_EQUAL_INT16(38, b.x);
    TEST_ASSERT_TRUE(qr::place(120, 120, 29, 6, 240).empty()); // 198 px: corners outside
    TEST_ASSERT_TRUE(qr::place(60, 120, 29, 4, 240).empty());  // off centre
}

// ---- Start screen ----

void test_start_screen_is_late_after_5_s(void) {
    start_screen::Timer t;
    TEST_ASSERT_FALSE(start_screen::isLate(t, 300, false));    // boot
    TEST_ASSERT_FALSE(start_screen::isLate(t, 5300, false));
    TEST_ASSERT_TRUE(start_screen::isLate(t, 5301, false));
    TEST_ASSERT_TRUE(start_screen::isLate(t, 6000, true));     // an address does not restart it
    TEST_ASSERT_FALSE(start_screen::isLate(t, 9000, false));   // lost: from the start
    TEST_ASSERT_TRUE(start_screen::isLate(t, 14001, false));
    TEST_ASSERT_TRUE(start_screen::isLate(t, 100, false));     // millis() wrapped: stays
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_ring_covers_the_arc_clockwise);
    RUN_TEST(test_ring_changed_boxes);
    RUN_TEST(test_qr_text_from_two_elements);
    RUN_TEST(test_qr_must_fit_the_round_display);
    RUN_TEST(test_start_screen_is_late_after_5_s);
    return UNITY_END();
}
