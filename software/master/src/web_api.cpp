#include "web_api.h"

#include <stdlib.h>
#include <string.h>
#include "clock_engine.h"
#include "color.h"
#include "mailbox.h"
#include "movements.h"
#include "notice.h"
#include "settings.h"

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
    answer(r == settings::OK, r == settings::ERR_TOO_BIG ? "too many dials"
                              : r == settings::ERR_SIZE  ? "no clock has this size" : "a value is out of range");
}

// --- GET ---

void getSettings() {
    const settings::Values&      v = settings::get();
    const movements::Settings&   m = settings::movements();
    const settings::Look&        l = settings::look();
    const mailbox::GridPos       view = settings::view();

    String rows;
    for (uint8_t i = 0; i < v.rowCount; i++) rows += (i > 0 ? " " : "") + String(v.rowLengths[i]);
    String mix, each;      // each: see postMovements()
    for (movements::Number n = 0; n < movements::COUNT; n++) {
        const movements::Movement& one = m.each[n];
        if (m.mix >> n & 1) mix += (mix.isEmpty() ? "" : " ") + String(movements::name(n));
        char text[48];
        snprintf(text, sizeof(text), "%s%s,%u,%u,%u,%u,%s,%u", n > 0 ? " " : "", movements::name(n), one.durationS, one.holdS,
                 one.feel.speedUp, one.feel.brake, transitions::name(one.feel.ending), one.feel.sizeDeg);
        each += text;
    }
    char hands[7], hands2[7], back[7], back2[7];
    color::toHex(l.handColor, hands);
    color::toHex(l.handColor2, hands2);
    color::toHex(l.backColor, back);
    color::toHex(l.backColor2, back2);
    const settings::Night& n = settings::night();

    static char json[1600];
    snprintf(json, sizeof(json),
             "{\"revision\":%u,"
             "\"movements\":{\"level\":\"%s\",\"mix\":\"%s\",\"character\":\"%s\",\"pace\":%u,\"values\":\"%s\"},"
             "\"night\":{\"on\":%u,\"from\":\"%02u:%02u\",\"to\":\"%02u:%02u\",\"brightness\":%u,\"calm\":%u},"
             "\"hands\":\"#%s\",\"hands2\":\"#%s\",\"back\":\"#%s\",\"back2\":\"#%s\",\"gradient\":\"%s\",\"travels\":%u,\"length\":%u,\"width\":%u,\"style\":\"%s\","
             "\"brightness\":%u,\"rotation\":%u,"
             "\"rows\":\"%s\",\"vertical\":%u,\"row0last\":%u,\"pos0last\":%u,\"viewx\":%u,\"viewy\":%u}",
             settings::revision(), movements::name(m.level), mix.c_str(), movements::name(m.character), m.pace, each.c_str(),
             n.on, n.fromHour, n.fromMinute, n.toHour, n.toMinute, n.brightnessPct, n.calm,
             hands, hands2, back, back2, color::name(l.gradient), l.travels, l.lengthPct, l.width,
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

bool yesNoIfSent(const char* name, uint16_t* out) {
    bool on = *out;
    if (web->hasArg(name) && !yesNo(name, &on)) return false;
    *out = on;
    return true;
}

// "line,16,0,40,40,smooth,3": name, duration and pause in s, speeding up and braking
// in %, ending, size in degrees.
bool readMovement(const char* word, movements::Settings* m) {
    char     name[12], ending[8], rest;
    unsigned v[5];
    if (sscanf(word, "%11[a-z],%3u,%3u,%3u,%3u,%7[a-z],%3u%c", name, &v[0], &v[1], &v[2], &v[3], ending, &v[4], &rest) != 7) return false;
    movements::Number n;
    mailbox::Ending   e;
    if (!movements::fromName(name, &n) || !transitions::fromName(ending, &e)) return false;
    for (const unsigned x : v) {
        if (x > 255) return false;
    }
    m->each[n] = {uint8_t(v[0]), uint8_t(v[1]), {uint8_t(v[2]), uint8_t(v[3]), e, uint8_t(v[4])}};
    return true;
}

// mix: names with spaces in between. values: the movements that change, as in
// readMovement(), with spaces in between. So all of them fit into one request.
void postMovements() {
    movements::Settings m = settings::movements();
    uint8_t pace = uint8_t(m.pace);
    if ((web->hasArg("level") && !movements::fromName(text("level").c_str(), &m.level)) ||
        (web->hasArg("character") && !movements::fromName(text("character").c_str(), &m.character)) ||
        !numberIfSent("pace", &pace) ||
        !words("values", [&](const char* word) { return readMovement(word, &m); })) {
        return answer(false);
    }
    m.pace = pace;
    if (web->hasArg("mix")) {
        m.mix = 0;
        const bool known = words("mix", [&](const char* word) {
            movements::Number n;
            if (!movements::fromName(word, &n)) return false;
            m.mix |= 1 << n;
            return true;
        });
        if (!known) return answer(false);
    }
    answer(settings::setMovements(m));
}

// "22:30". Missing: nothing changes.
bool clockTimeIfSent(const char* name, uint8_t* hour, uint8_t* minute) {
    if (!web->hasArg(name)) return true;
    const String value = text(name);
    unsigned h, m;
    char rest;
    if (sscanf(value.c_str(), "%2u:%2u%c", &h, &m, &rest) != 2 || h > 23 || m > 59) return false;
    *hour   = uint8_t(h);
    *minute = uint8_t(m);
    return true;
}

void postNight() {
    settings::Night n = settings::night();
    if (!numberIfSent("on", &n.on) || !clockTimeIfSent("from", &n.fromHour, &n.fromMinute) || !clockTimeIfSent("to", &n.toHour, &n.toMinute) ||
        !numberIfSent("brightness", &n.brightnessPct) || !numberIfSent("calm", &n.calm)) {
        return answer(false);
    }
    answer(settings::setNight(n));
}

bool colorIfSent(const char* name, uint16_t* out) { return !web->hasArg(name) || color::parse(text(name).c_str(), out); }

void postPlay() {
    movements::Number n;
    if (!movements::fromName(text("name").c_str(), &n)) return answer(false);
    answer(clock_engine::play(n), "the clock doesn't know the time yet");
}

void postLook() {
    settings::Look l = settings::look();
    if (!colorIfSent("hands", &l.handColor) || !colorIfSent("hands2", &l.handColor2) ||
        !colorIfSent("back", &l.backColor) || !colorIfSent("back2", &l.backColor2) ||
        (web->hasArg("gradient") && !color::fromName(text("gradient").c_str(), &l.gradient)) ||
        !yesNoIfSent("travels", &l.travels) ||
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
    answer(settings::setLayout(rows, count, o));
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
    onPost("/api/movements",   postMovements);
    onPost("/api/play",        postPlay);
    onPost("/api/look",        postLook);
    onPost("/api/night",       postNight);
    onPost("/api/style",       postStyle);
    onPost("/api/display",     postDisplay);
    onPost("/api/layout",      postLayout);
    onPost("/api/view",        postView);
    onPost("/api/test",        postTest);
}

}  // namespace web_api
