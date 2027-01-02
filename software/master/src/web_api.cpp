#include "web_api.h"

#include <stdlib.h>
#include <string.h>
#include "choreographies.h"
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
    answer(r == settings::OK, r == settings::ERR_TOO_BIG ? "too many dials"
                              : r == settings::ERR_SIZE  ? "no clock has this size" : "a value is out of range");
}

// --- GET ---

// The names of the ticked entries of a list, with spaces in between.
String names(uint8_t ticked, uint8_t count, const char* (*name)(uint8_t)) {
    String list;
    for (uint8_t i = 0; i < count; i++) {
        if (ticked >> i & 1) list += (list.isEmpty() ? "" : " ") + String(name(i));
    }
    return list;
}

void getSettings() {
    const settings::Values&      v = settings::get();
    const settings::Transitions& t = settings::transitions();
    const settings::Look&        l = settings::look();
    const mailbox::GridPos       view = settings::view();

    const settings::Choreographies& c = settings::choreographies();

    String rows;
    for (uint8_t i = 0; i < v.rowCount; i++) rows += (i > 0 ? " " : "") + String(v.rowLengths[i]);
    const String ticked  = names(t.ticked, transitions::COUNT, [](uint8_t i) { return transitions::name(transitions::Transition(i)); });
    const String dancing = names(c.ticked, choreographies::COUNT, [](uint8_t i) { return choreographies::name(choreographies::Choreography(i)); });
    String dances;
    for (uint8_t i = 0; i < choreographies::COUNT; i++) {
        const settings::Dance& d = c.dances[i];
        char text[140];
        snprintf(text, sizeof(text), ",\"%s\":{\"duration\":%u,\"hold\":%u,\"speedup\":%u,\"brake\":%u,\"ending\":\"%s\",\"size\":%u}",
                 choreographies::name(choreographies::Choreography(i)), d.durationS, d.holdS, d.feel.speedUp, d.feel.brake,
                 transitions::name(d.feel.ending), d.feel.sizeDeg);
        dances += text;
    }
    char hands[7], hands2[7], back[7], back2[7];
    color::toHex(l.handColor, hands);
    color::toHex(l.handColor2, hands2);
    color::toHex(l.backColor, back);
    color::toHex(l.backColor2, back2);
    const settings::Night& n = settings::night();

    static char json[1600];
    snprintf(json, sizeof(json),
             "{\"revision\":%u,\"kind\":\"%s\",\"ticked\":\"%s\",\"duration\":%u,\"speedup\":%u,\"brake\":%u,\"ending\":\"%s\",\"size\":%u,"
             "\"choreographies\":{\"ticked\":\"%s\"%s},"
             "\"night\":{\"on\":%u,\"from\":\"%02u:%02u\",\"to\":\"%02u:%02u\",\"brightness\":%u,\"calm\":%u},"
             "\"hands\":\"#%s\",\"hands2\":\"#%s\",\"back\":\"#%s\",\"back2\":\"#%s\",\"gradient\":\"%s\",\"length\":%u,\"width\":%u,\"style\":\"%s\","
             "\"brightness\":%u,\"rotation\":%u,"
             "\"rows\":\"%s\",\"vertical\":%u,\"row0last\":%u,\"pos0last\":%u,\"viewx\":%u,\"viewy\":%u}",
             settings::revision(), settings::kind() == settings::KIND_CHOREOGRAPHIES ? "choreographies" : "transitions", ticked.c_str(), t.durationS, t.feel.speedUp, t.feel.brake, transitions::name(t.feel.ending), t.feel.sizeDeg,
             dancing.c_str(), dances.c_str(),
             n.on, n.fromHour, n.fromMinute, n.toHour, n.toMinute, n.brightnessPct, n.calm,
             hands, hands2, back, back2, color::name(l.gradient), l.lengthPct, l.width,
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

bool feelIfSent(mailbox::Feel* f) {
    return numberIfSent("speedup", &f->speedUp) && numberIfSent("brake", &f->brake) && numberIfSent("size", &f->sizeDeg) &&
           (!web->hasArg("ending") || transitions::fromName(text("ending").c_str(), &f->ending));
}

// "ticked": names with spaces in between. One: the type of the list's entries.
template <typename One>
bool tickedIfSent(uint8_t* ticked, bool (*fromName)(const char*, One*)) {
    if (!web->hasArg("ticked")) return true;
    *ticked = 0;
    return words("ticked", [&](const char* word) {
        One one;
        if (!fromName(word, &one)) return false;
        *ticked |= 1 << one;
        return true;
    });
}

void postTransitions() {
    settings::Transitions t = settings::transitions();
    if (!tickedIfSent<transitions::Transition>(&t.ticked, transitions::fromName) ||
        !numberIfSent("duration", &t.durationS) || !feelIfSent(&t.feel)) {
        return answer(false);
    }
    answer(settings::setTransitions(t));
}

// name: the choreography that the timing is for. Without it: for all of them.
void postChoreographies() {
    settings::Choreographies c = settings::choreographies();
    choreographies::Choreography only = choreographies::COUNT;
    if (!tickedIfSent<choreographies::Choreography>(&c.ticked, choreographies::fromName) ||
        (web->hasArg("name") && !choreographies::fromName(text("name").c_str(), &only))) {
        return answer(false);
    }
    for (uint8_t i = 0; i < choreographies::COUNT; i++) {
        if (only != choreographies::COUNT && only != i) continue;
        settings::Dance& d = c.dances[i];
        if (!numberIfSent("duration", &d.durationS) || !numberIfSent("hold", &d.holdS) || !feelIfSent(&d.feel)) return answer(false);
    }
    answer(settings::setChoreographies(c));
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

void postKind() {
    const String kind = text("kind");
    if      (kind == "transitions")    answer(settings::setKind(settings::KIND_TRANSITIONS));
    else if (kind == "choreographies") answer(settings::setKind(settings::KIND_CHOREOGRAPHIES));
    else                               answer(false);
}

// name: a transition or a choreography. No name is in both lists.
void postPlay() {
    const String name = text("name");
    transitions::Transition      t;
    choreographies::Choreography c;
    bool played;
    if      (transitions::fromName(name.c_str(), &t))    played = clock_engine::play(t);
    else if (choreographies::fromName(name.c_str(), &c)) played = clock_engine::play(c);
    else return answer(false);
    answer(played, "the clock doesn't know the time yet");
}

void postLook() {
    settings::Look l = settings::look();
    if (!colorIfSent("hands", &l.handColor) || !colorIfSent("hands2", &l.handColor2) ||
        !colorIfSent("back", &l.backColor) || !colorIfSent("back2", &l.backColor2) ||
        (web->hasArg("gradient") && !color::fromName(text("gradient").c_str(), &l.gradient)) ||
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
    onPost("/api/transitions", postTransitions);
    onPost("/api/choreographies", postChoreographies);
    onPost("/api/kind",        postKind);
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
