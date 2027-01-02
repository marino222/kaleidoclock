#include "replica.h"

#include <errno.h>
#include <string.h>
#include <Arduino.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <lwip/sockets.h>
#include "clock_engine.h"
#include "color.h"
#include "mailbox.h"
#include "settings.h"

namespace replica {

namespace {

constexpr uint32_t GIVE_UP_MS = 5000;   // a page that took nothing for this long is gone,
                                        // e.g. a phone that left the Wi-Fi
constexpr uint8_t  DIAL_CHARS = 13;     // see writeHands()

// The longest message: the hands of a full grid.
constexpr size_t   MAX_MESSAGE = mailbox::MAX_GRID * DIAL_CHARS + 32;

struct Viewer {
    NetworkClient client;
    bool          open     = false;
    bool          hasLook  = false;     // got the current look
    uint32_t      lastOkMs = 0;         // when it last took something
    char          rest[MAX_MESSAGE];    // the end of a message that went out only in part
    size_t        restLength = 0;
};

// What the look message is made of.
struct Look {
    uint16_t                revision;
    uint8_t                 width, height;
    protocol::ClockInitData hands;
};

Viewer   viewers[MAX_VIEWERS];
Look     look       = {};
uint32_t lastSendMs = 0;
char     message[MAX_MESSAGE];

// Sending has to wait while the radio can't: unsent messages would pile up in
// the heap. During a search for networks that left only 1.7 KB on the classic
// ESP32. The reserve covers bad reception too. Not ESP.getFreeHeap(): on the
// classic ESP32 that counts memory the network can't use.
constexpr uint32_t HEAP_RESERVE = 16 * 1024;

bool mustPause() {
    return WiFi.scanComplete() == WIFI_SCAN_RUNNING || heap_caps_get_free_size(MALLOC_CAP_8BIT) < HEAP_RESERVE;
}

// Hands over as much as fits into the send buffer of the connection, without
// waiting. Returns how much that was. Closes the connection if the page is gone.
// NetworkClient::connected() is no help there: it stays true after the page
// closed the connection.
size_t push(Viewer& v, const char* text, size_t length) {
    const int sent = ::send(v.client.fd(), text, length, MSG_DONTWAIT);
    if (sent > 0) {
        v.lastOkMs = millis();
        return sent;
    }
    const bool full = errno == EAGAIN || errno == EWOULDBLOCK;
    if (!full || millis() - v.lastOkMs > GIVE_UP_MS) {
        v.client.stop();
        v.open = false;
    }
    return 0;
}

// Sends a message. False if the page is still busy with an earlier one: then it
// misses this one. The end of a message is never lost, or the next one would
// be unreadable.
bool send(Viewer& v, const char* text, size_t length) {
    if (v.restLength > 0) {
        const size_t sent = push(v, v.rest, v.restLength);
        v.restLength -= sent;
        memmove(v.rest, v.rest + sent, v.restLength);
        if (v.restLength > 0) return false;
    }
    const size_t sent = push(v, text, length);
    if (sent == 0) return false;
    v.restLength = length - sent;
    memcpy(v.rest, text + sent, v.restLength);
    return true;
}

// Lengths in % of the face radius, widths in px of the 240 px display.
size_t writeLook() {
    const protocol::ClockInitData& h = look.hands;
    char back[7], color1[7], color2[7];
    color::toHex(h.bgColor, back);
    color::toHex(h.hand1Color, color1);
    color::toHex(h.hand2Color, color2);
    return snprintf(message, sizeof(message),
                    "event: look\ndata: {\"revision\":%u,\"width\":%u,\"height\":%u,\"back\":\"#%s\","
                    "\"colors\":[\"#%s\",\"#%s\"],\"lengths\":[%u,%u],\"widths\":[%u,%u]}\n\n",
                    look.revision, look.width, look.height, back, color1, color2,
                    h.hand1LengthPct, h.hand2LengthPct, h.hand1Thickness, h.hand2Thickness);
}

char* writeHex(char* p, uint16_t value, uint8_t digits) {
    while (digits-- > 0) *p++ = "0123456789abcdef"[(value >> (digits * 4)) & 15];
    return p;
}

// 13 hex digits per dial, no separators: angle 1, 2, 3 in tenths of a degree
// (3 digits each), level of hands 1 and 2, level of hand 3 (2 digits each).
// A dial that does not show the clock: 13 times '-'.
size_t writeHands() {
    static mailbox::Shown shown;   // not on the control task's stack
    mailbox::getShown(shown);
    const auto other = mailbox::notShowingClock();

    char* p = message + snprintf(message, sizeof(message), "event: hands\ndata: ");
    for (uint8_t i = 0; i < look.width * look.height; i++) {
        if (other[i]) {
            memset(p, '-', DIAL_CHARS);
            p += DIAL_CHARS;
            continue;
        }
        const protocol::ClockNodeData& n = shown.nodes[i];
        p = writeHex(p, n.angle1DeciDeg, 3);
        p = writeHex(p, n.angle2DeciDeg, 3);
        p = writeHex(p, n.angle3DeciDeg, 3);
        p = writeHex(p, n.level12, 2);
        p = writeHex(p, n.level3, 2);
    }
    *p++ = '\n';
    *p++ = '\n';
    return p - message;
}

// Reads the current look. After a change every page needs it again.
void readLook() {
    const mailbox::Settings s = settings::toMailbox(settings::get());
    const Look now = {settings::revision(), s.gridWidth, s.gridHeight, clock_engine::look()};
    if (memcmp(&now, &look, sizeof(Look)) == 0) return;   // no padding: only bytes
    look = now;
    for (Viewer& v : viewers) v.hasLook = false;
}

}  // namespace

bool addViewer(NetworkClient client) {
    for (Viewer& v : viewers) {
        if (v.open) continue;
        v.client   = client;
        v.open     = true;
        v.hasLook  = false;
        v.lastOkMs = millis();
        v.restLength = 0;
        // No setNoDelay(true): then every small message on its way occupies a
        // packet of 1.5 KB, 28 KB in all when the radio stalls.
        static const char HEAD[] = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                                   "Cache-Control: no-store\r\n\r\n";
        send(v, HEAD, sizeof(HEAD) - 1);
        return true;
    }
    return false;
}

void poll() {
    if (millis() - lastSendMs < PERIOD_MS) return;
    lastSendMs = millis();

    bool anyOpen = false;
    for (const Viewer& v : viewers) anyOpen |= v.open;
    if (!anyOpen) return;
    if (mustPause()) {
        for (Viewer& v : viewers) v.lastOkMs = millis();   // not the page's fault
        return;
    }

    readLook();
    size_t length = writeLook();
    for (Viewer& v : viewers) {
        if (v.open && !v.hasLook) v.hasLook = send(v, message, length);
    }
    length = writeHands();
    for (Viewer& v : viewers) {
        if (v.open && v.hasLook) send(v, message, length);
    }
}

}  // namespace replica
