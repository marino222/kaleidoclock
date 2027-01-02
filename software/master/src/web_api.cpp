#include "web_api.h"

#include <stdlib.h>
#include <string.h>
#include "clock_engine.h"
#include "color.h"
#include "mailbox.h"
#include "notice.h"
#include "settings.h"
#include "transitions.h"

namespace web_api {

namespace {

WebServer* web = nullptr;

// --- Reading the values of a request ---

String text(const char* name) { return web->arg(name); }

// A whole number 0..255. False if it is missing or something else.
bool number(const char* name, uint8_t* out) {
    const String value = text(name);
    char* end;
    const unsigned long n = strtoul(value.c_str(), &end, 10);
    if (value.isEmpty() || !isdigit(value[0]) || *end != '\0' || n > 255) return false;
    *out = uint8_t(n);
    return true;
}

// 0 or 1.
bool yesNo(const char* name, bool* out) {
    const String value = text(name);
    if (value != "0" && value != "1") return false;
    *out = value == "1";
    return true;
}

// A number with an optional sign and decimals.
bool decimal(const char* name, float* out) {
    const String value = text(name);
    char* end;
    *out = strtof(value.c_str(), &end);
    return !value.isEmpty() && *end == '\0' && isfinite(*out);
}

void answer(bool ok, const char* reason = "a value is missing or out of range") {
    web->send(ok ? 200 : 400, "text/plain", ok ? "ok" : reason);
}

void answer(settings::Result r) {
    answer(r == settings::OK, r == settings::ERR_TOO_BIG ? "too many dials" : "a value is out of range");
}

// --- GET ---

void getSettings() {
    const settings::Values&      v = settings::get();
    const settings::Transitions& t = settings::transitions();
    const settings::Look&        l = settings::look();
    const mailbox::GridPos       view = settings::view();

    String rows, ticked;
    for (uint8_t i = 0; i < v.rowCount; i++) rows += (i > 0 ? " " : "") + String(v.rowLengths[i]);
    for (uint8_t i = 0; i < transitions::COUNT; i++) {
        if (t.ticked >> i & 1) ticked += (ticked.isEmpty() ? "" : " ") + String(transitions::name(transitions::Transition(i)));
    }
    char hands[7], back[7];
    color::toHex(l.handColor, hands);
    color::toHex(l.backColor, back);

    static char json[900];   // the rows of 72 single dials: 144 characters
    snprintf(json, sizeof(json),
             "{\"revision\":%u,\"ticked\":\"%s\",\"duration\":%u,\"speedup\":%u,\"brake\":%u,\"ending\":\"%s\",\"size\":%u,"
             "\"hands\":\"#%s\",\"back\":\"#%s\",\"length\":%u,\"width\":%u,\"style\":\"%s\","
             "\"brightness\":%u,\"rotation\":%u,"
             "\"rows\":\"%s\",\"vertical\":%u,\"row0last\":%u,\"pos0last\":%u,\"viewx\":%u,\"viewy\":%u}",
             settings::revision(), ticked.c_str(), t.durationS, t.feel.speedUp, t.feel.brake, transitions::name(t.feel.ending), t.feel.sizeDeg,
             hands, back, l.lengthPct, l.width,
             settings::digitStyle() == settings::STYLE_CLOSED ? "closed" : "mechanical",
             v.brightnessPct, v.rotation,
             rows.c_str(), v.orientation.rowsVertical, v.orientation.row0Last, v.orientation.pos0Last, view.x, view.y);
    web->sendHeader("Cache-Control", "no-store");
    web->send(200, "application/json", json);
}

// --- POST ---

// Reads words separated by spaces. Calls take(word) for each one, false ends it.
template <typename Fn>
bool words(const char* name, Fn take) {
    String list = text(name);
    if (list.isEmpty()) return true;
    for (char* word = strtok(list.begin(), " "); word != nullptr; word = strtok(nullptr, " ")) {
        if (!take(word)) return false;
    }
    return true;
}

// The page sends only what the user changed. What is missing stays as it is, so
// a page that shows old values cannot bring them back.
bool numberIfSent(const char* name, uint8_t* out) { return !web->hasArg(name) || number(name, out); }

void postTransitions() {
    settings::Transitions t = settings::transitions();
    bool ok = true;
    if (web->hasArg("ticked")) {
        t.ticked = 0;
        ok = words("ticked", [&](const char* word) {
            transitions::Transition one;
            if (!transitions::fromName(word, &one)) return false;
            t.ticked |= 1 << one;
            return true;
        });
    }
    if (!ok || !numberIfSent("duration", &t.durationS) || !numberIfSent("speedup", &t.feel.speedUp) ||
        !numberIfSent("brake", &t.feel.brake) || !numberIfSent("size", &t.feel.sizeDeg) ||
        (web->hasArg("ending") && !transitions::fromName(text("ending").c_str(), &t.feel.ending))) {
        return answer(false);
    }
    answer(settings::setTransitions(t));
}

void postPlay() {
    transitions::Transition t;
    if (!transitions::fromName(text("name").c_str(), &t)) return answer(false);
    answer(clock_engine::play(t), "the clock shows no time");
}

void postLook() {
    settings::Look l = settings::look();
    if ((web->hasArg("hands") && !color::parse(text("hands").c_str(), &l.handColor)) ||
        (web->hasArg("back") && !color::parse(text("back").c_str(), &l.backColor)) ||
        !numberIfSent("length", &l.lengthPct) || !numberIfSent("width", &l.width)) {
        return answer(false);
    }
    answer(settings::setLook(l));
}

void postStyle() {
    const String style = text("style");
    if      (style == "mechanical") answer(settings::setDigitStyle(settings::STYLE_MECHANICAL));
    else if (style == "closed")     answer(settings::setDigitStyle(settings::STYLE_CLOSED));
    else                            answer(false);
}

void postDisplay() {
    uint8_t brightness = settings::get().brightnessPct, rotation = settings::get().rotation;
    if (!numberIfSent("brightness", &brightness) || !numberIfSent("rotation", &rotation) || brightness > 100 || rotation > 3) {
        return answer(false);
    }
    settings::setBrightness(brightness);
    answer(settings::setRotation(rotation));
}

void postLayout() {
    uint8_t rows[protocol::MAX_ADDR_ROWS];
    uint8_t count = 0;
    mailbox::Orientation o{};
    const bool ok = words("rows", [&](const char* word) {
        char* end;
        const unsigned long n = strtoul(word, &end, 10);
        if (*end != '\0' || !isdigit(word[0]) || n > 255 || count == protocol::MAX_ADDR_ROWS) return false;
        rows[count++] = uint8_t(n);
        return true;
    });
    if (!ok || !yesNo("vertical", &o.rowsVertical) || !yesNo("row0last", &o.row0Last) || !yesNo("pos0last", &o.pos0Last)) {
        return answer(false);
    }
    const settings::Result r = settings::setLayout(rows, count);
    answer(r != settings::OK ? r : settings::setOrientation(o));
}

void postView() {
    mailbox::GridPos pos;
    if (!number("x", &pos.x) || !number("y", &pos.y)) return answer(false);
    answer(settings::setView(pos));
}

// The same as the command diag.
bool setDiag() {
    bool on;
    if (!yesNo("on", &on)) return false;
    const uint8_t mode = on ? protocol::DIAG_SHOW_ADDRESS : protocol::DIAG_NORMAL;
    mailbox::GridPos pos;
    if (web->hasArg("x") || web->hasArg("y")) {
        if (!number("x", &pos.x) || !number("y", &pos.y) || !settings::onGrid(pos)) return false;
        mailbox::setDiagMode(pos, mode);
        return true;
    }
    const mailbox::Settings s = settings::toMailbox(settings::get());
    for (pos.y = 0; pos.y < s.gridHeight; pos.y++) {
        for (pos.x = 0; pos.x < s.gridWidth; pos.x++) mailbox::setDiagMode(pos, mode);
    }
    return true;
}

void postTest() {
    constexpr uint32_t MS = 2000;   // a soft start, and the time for a move
    const String what = text("do");
    float a, b;
    if (what == "time") {
        clock_engine::showTime();
        answer(true);
    } else if (what == "wave") {
        answer(decimal("speed", &a) && clock_engine::wave(a, MS, mailbox::CURVE_EASE_IN_OUT));
    } else if (what == "move") {
        answer(decimal("deg1", &a) && decimal("deg2", &b) && clock_engine::move(a, b, MS, mailbox::CURVE_EASE_IN_OUT));
    } else if (what == "numbers") {
        bool on;
        if (!yesNo("on", &on)) return answer(false);
        notice::showNumbers(on);
        answer(true);
    } else {
        answer(what == "diag" && setDiag());
    }
}

void onPost(const char* path, void (*handler)()) {
    web->on(path, HTTP_POST, [handler]() { if (fromOurPage(*web)) handler(); });
}

}  // namespace

bool fromOurPage(WebServer& server) {
    if (server.hasHeader(OWN_HEADER)) return true;
    server.send(403, "text/plain", "forbidden");
    return false;
}

void begin(WebServer& server) {
    web = &server;
    server.on("/api/settings", HTTP_GET, getSettings);
    onPost("/api/transitions", postTransitions);
    onPost("/api/play",        postPlay);
    onPost("/api/look",        postLook);
    onPost("/api/style",       postStyle);
    onPost("/api/display",     postDisplay);
    onPost("/api/layout",      postLayout);
    onPost("/api/view",        postView);
    onPost("/api/test",        postTest);
}

}  // namespace web_api
