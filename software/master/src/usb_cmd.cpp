#include "usb_cmd.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <stdlib.h>
#include <string.h>
#include <esp_log.h>
#include "choreographies.h"
#include "clock_engine.h"
#include "color.h"
#include "settings.h"
#include "time_source.h"
#include "transitions.h"
#include "widget_engine.h"
#include "update_tx.h"
#include "wifi_link.h"

namespace usb_cmd {

namespace {

// Longest command: `layout` with 72 rows, "1 " each: ~170 characters.
constexpr size_t MAX_LINE = 200;

char   line[MAX_LINE + 1];
size_t lineLen  = 0;
bool   overflow = false;   // the current line is too long: ignored up to its end

// Slave update ("u"). From "ready" to "done" every other command gets "busy".
constexpr uint32_t UPLOAD_TIMEOUT_MS = 2000;   // no byte from the PC for this long: give up
bool              updating    = false;         // between "ready" and "done"
bool              receiving   = false;         // the image bytes are coming in
uint32_t          expectedCrc = 0;
uint32_t          lastByteMs  = 0;
update_tx::Status shown{};                     // the last status a reply line was printed for

// Reads a whole number 0..255. False if `text` is missing or not such a number.
bool parseByte(const char* text, uint8_t* out) {
    if (text == nullptr || *text == '\0') return false;
    char* end;
    const unsigned long value = strtoul(text, &end, 10);
    if (*end != '\0' || value > 255) return false;
    *out = uint8_t(value);
    return true;
}

// "first" -> false, "last" -> true. False if neither.
bool parseFirstLast(const char* text, bool* last) {
    if (text == nullptr) return false;
    if (strcmp(text, "first") == 0) { *last = false; return true; }
    if (strcmp(text, "last")  == 0) { *last = true;  return true; }
    return false;
}

// A number with an optional sign and decimals: "90", "-45", "12.5".
bool parseFloat(const char* text, float* out) {
    if (text == nullptr || *text == '\0') return false;
    char* end;
    *out = strtof(text, &end);
    return *end == '\0';
}

// Milliseconds, 0..4294967295.
bool parseMs(const char* text, uint32_t* out) {
    if (text == nullptr || *text == '\0' || *text == '-') return false;
    char* end;
    *out = uint32_t(strtoul(text, &end, 10));
    return *end == '\0';
}

bool parseCurve(const char* text, mailbox::Curve* out) {
    if (text == nullptr) return false;
    if (strcmp(text, "linear") == 0) { *out = mailbox::CURVE_LINEAR;      return true; }
    if (strcmp(text, "ease") == 0)   { *out = mailbox::CURVE_EASE_IN_OUT; return true; }
    if (strcmp(text, "bounce") == 0) { *out = mailbox::CURVE_BOUNCE;      return true; }
    return false;
}

// The optional "[ms [curve]]" at the end of wave and move. Without: 0 ms,
// linear. False on a bad word or one too many.
bool parseRamp(uint32_t* ms, mailbox::Curve* curve) {
    *ms    = 0;
    *curve = mailbox::CURVE_LINEAR;
    const char* word = strtok(nullptr, " ");
    if (word == nullptr) return true;
    if (!parseMs(word, ms)) return false;
    word = strtok(nullptr, " ");
    if (word == nullptr) return true;
    if (!parseCurve(word, curve)) return false;
    return strtok(nullptr, " ") == nullptr;
}

void reply(settings::Result r) {
    switch (r) {
        case settings::OK:          Serial.println("ok");               break;
        case settings::ERR_RANGE:   Serial.println("error range");      break;
        case settings::ERR_TOO_BIG: Serial.println("error too big");    break;
        case settings::ERR_SIZE:    Serial.println("error size");       break;
    }
}

// --- One function per command. `next()` returns the next word, or nullptr ---

const char* next() { return strtok(nullptr, " "); }

// layout <h|v> <first|last> <first|last> <nodes per row> ...
void cmdLayout() {
    const char* direction = next();
    mailbox::Orientation o{};
    if (direction == nullptr || (strcmp(direction, "h") != 0 && strcmp(direction, "v") != 0) ||
        !parseFirstLast(next(), &o.row0Last) || !parseFirstLast(next(), &o.pos0Last)) {
        Serial.println("error syntax");
        return;
    }
    o.rowsVertical = direction[0] == 'v';
    uint8_t rows[protocol::MAX_ADDR_ROWS];
    uint8_t count = 0;
    for (const char* word = next(); word != nullptr; word = next()) {
        if (count == protocol::MAX_ADDR_ROWS) { reply(settings::ERR_RANGE); return; }
        if (!parseByte(word, &rows[count])) { Serial.println("error syntax"); return; }
        count++;
    }
    reply(settings::setLayout(rows, count, o));   // no number at all: ERR_RANGE
}

void replyOk(bool ok) {
    Serial.println(ok ? "ok" : "error range");
}

void cmdWave() {
    float          speed;
    uint32_t       ms;
    mailbox::Curve curve;
    if (!parseFloat(next(), &speed) || !parseRamp(&ms, &curve)) { Serial.println("error syntax"); return; }
    replyOk(clock_engine::wave(speed, ms, curve));
}

void cmdMove() {
    float          deg1, deg2;
    uint32_t       ms;
    mailbox::Curve curve;
    if (!parseFloat(next(), &deg1) || !parseFloat(next(), &deg2) || !parseRamp(&ms, &curve)) {
        Serial.println("error syntax");
        return;
    }
    replyOk(clock_engine::move(deg1, deg2, ms, curve));
}

// Reads "x y" into a grid position. False if missing or not numbers.
bool parsePos(mailbox::GridPos* pos) {
    return parseByte(next(), &pos->x) && parseByte(next(), &pos->y);
}

// "diag x y m" or "diag all m". m: 0 = normal, 1 = diagnostic screen.
void cmdDiag() {
    const char* first = next();
    if (first == nullptr) { Serial.println("error syntax"); return; }
    const bool all = strcmp(first, "all") == 0;
    mailbox::GridPos pos{};
    uint8_t mode;
    if ((!all && (!parseByte(first, &pos.x) || !parseByte(next(), &pos.y))) || !parseByte(next(), &mode)) {
        Serial.println("error syntax");
        return;
    }
    if (mode > protocol::DIAG_SHOW_ADDRESS || (!all && !settings::onGrid(pos))) {
        Serial.println("error range");
        return;
    }
    if (all) {
        const mailbox::Settings s = settings::toMailbox(settings::get());
        for (uint8_t y = 0; y < s.gridHeight; y++) {
            for (uint8_t x = 0; x < s.gridWidth; x++) mailbox::setDiagMode({x, y}, mode);
        }
    } else {
        mailbox::setDiagMode(pos, mode);   // the one direct mailbox call (usb_cmd.h)
    }
    Serial.println("ok");
}

// "text x y <text>": the rest of the line is the text, spaces included.
void cmdText() {
    mailbox::GridPos pos;
    if (!parsePos(&pos)) { Serial.println("error syntax"); return; }
    const char* text = strtok(nullptr, "");   // no delimiter: everything that is left
    if (text == nullptr || *text == '\0') { Serial.println("error syntax"); return; }
    replyOk(widget_engine::text(pos, text));
}

void cmdClock() {
    mailbox::GridPos pos;
    if (!parsePos(&pos)) { Serial.println("error syntax"); return; }
    replyOk(clock_engine::clockAt(pos));
}

void cmdTime() {
    clock_engine::showTime();
    Serial.println("ok");
}

// style mechanical / style closed
void cmdStyle() {
    const char* word = next();
    if      (word != nullptr && strcmp(word, "mechanical") == 0) reply(settings::setDigitStyle(settings::STYLE_MECHANICAL));
    else if (word != nullptr && strcmp(word, "closed") == 0)     reply(settings::setDigitStyle(settings::STYLE_CLOSED));
    else                                                         Serial.println("error syntax");
}

// The rest of the line: names of a list. One: the type of its entries.
template <typename One>
bool parseTicked(uint8_t* ticked, bool (*fromName)(const char*, One*)) {
    *ticked = 0;
    for (const char* word = next(); word != nullptr; word = next()) {
        One one;
        if (!fromName(word, &one)) return false;
        *ticked |= 1 << one;
    }
    return true;
}

// <speed up %> <brake %> <ending> <size in degrees>
bool parseFeel(mailbox::Feel* f) {
    return parseByte(next(), &f->speedUp) && parseByte(next(), &f->brake) && transitions::fromName(next(), &f->ending) &&
           parseByte(next(), &f->sizeDeg);
}

// transitions <name> <name> ...
void cmdTransitions() {
    settings::Transitions t = settings::transitions();
    if (!parseTicked<transitions::Transition>(&t.ticked, transitions::fromName)) { Serial.println("error syntax"); return; }
    reply(settings::setTransitions(t));
}

// change <seconds> <feel>
void cmdChange() {
    settings::Transitions t = settings::transitions();
    if (!parseByte(next(), &t.durationS) || !parseFeel(&t.feel)) { Serial.println("error syntax"); return; }
    reply(settings::setTransitions(t));
}

// choreographies <name> <name> ...
void cmdChoreographies() {
    settings::Choreographies c = settings::choreographies();
    if (!parseTicked<choreographies::Choreography>(&c.ticked, choreographies::fromName)) { Serial.println("error syntax"); return; }
    reply(settings::setChoreographies(c));
}

// dance <name or all> <seconds> <seconds of pause> <feel>
void cmdDance() {
    settings::Choreographies c = settings::choreographies();
    const char* word = next();
    const bool  all  = word != nullptr && strcmp(word, "all") == 0;
    choreographies::Choreography one = choreographies::COUNT;
    settings::Dance d;
    if ((!all && !choreographies::fromName(word, &one)) || !parseByte(next(), &d.durationS) || !parseByte(next(), &d.holdS) ||
        !parseFeel(&d.feel)) {
        Serial.println("error syntax");
        return;
    }
    for (uint8_t i = 0; i < choreographies::COUNT; i++) {
        if (all || i == one) c.dances[i] = d;
    }
    reply(settings::setChoreographies(c));
}

// kind transitions / kind choreographies
void cmdKind() {
    const char* word = next();
    if      (word != nullptr && strcmp(word, "transitions") == 0)    reply(settings::setKind(settings::KIND_TRANSITIONS));
    else if (word != nullptr && strcmp(word, "choreographies") == 0) reply(settings::setKind(settings::KIND_CHOREOGRAPHIES));
    else                                                             Serial.println("error syntax");
}

// play <name of a transition or a choreography>
void cmdPlay() {
    const char* word = next();
    transitions::Transition      t;
    choreographies::Choreography c;
    bool played;
    if      (transitions::fromName(word, &t))    played = clock_engine::play(t);
    else if (choreographies::fromName(word, &c)) played = clock_engine::play(c);
    else { Serial.println("error syntax"); return; }
    Serial.println(played ? "ok" : "error no time");
}

// look <hands> <background> <length %> <width px>
void cmdLook() {
    settings::Look l = settings::look();
    l.gradient = color::GRADIENT_NONE;
    if (!color::parse(next(), &l.handColor) || !color::parse(next(), &l.backColor) ||
        !parseByte(next(), &l.lengthPct) || !parseByte(next(), &l.width)) {
        Serial.println("error syntax");
        return;
    }
    reply(settings::setLook(l));
}

// gradient none / gradient <direction> <hands> <background>
void cmdGradient() {
    settings::Look l = settings::look();
    if (!color::fromName(next(), &l.gradient) ||
        (l.gradient != color::GRADIENT_NONE && (!color::parse(next(), &l.handColor2) || !color::parse(next(), &l.backColor2)))) {
        Serial.println("error syntax");
        return;
    }
    reply(settings::setLook(l));
}

// "22:30"
bool parseClockTime(const char* word, uint8_t* hour, uint8_t* minute) {
    unsigned h, m;
    char rest;
    if (word == nullptr || sscanf(word, "%2u:%2u%c", &h, &m, &rest) != 2 || h > 23 || m > 59) return false;
    *hour   = uint8_t(h);
    *minute = uint8_t(m);
    return true;
}

// night on / night off / night <from> <to> <brightness %> <calm>
void cmdNight() {
    settings::Night n = settings::night();
    const char* word = next();
    if (word != nullptr && strcmp(word, "off") == 0) {
        n.on = 0;
    } else {
        n.on = 1;
        if ((word == nullptr || strcmp(word, "on") != 0) &&
            (!parseClockTime(word, &n.fromHour, &n.fromMinute) || !parseClockTime(next(), &n.toHour, &n.toMinute) ||
             !parseByte(next(), &n.brightnessPct) || !parseByte(next(), &n.calm))) {
            Serial.println("error syntax");
            return;
        }
    }
    reply(settings::setNight(n));
}

// view x y
void cmdView() {
    mailbox::GridPos pos;
    if (!parsePos(&pos)) { Serial.println("error syntax"); return; }
    reply(settings::setView(pos));
}

// Reads one "quoted" word and moves *text behind it. Names and passwords may
// contain spaces. nullptr if there is no such word.
char* quoted(char** text) {
    if (*text == nullptr) return nullptr;
    char* start = strchr(*text, '"');
    if (start == nullptr) return nullptr;
    char* end = strchr(++start, '"');
    if (end == nullptr) return nullptr;
    *end  = '\0';
    *text = end + 1;
    return start;
}

// wifi "name" "password". An open network: "".
void cmdWifi() {
    char*       rest     = strtok(nullptr, "");
    const char* ssid     = quoted(&rest);
    const char* password = quoted(&rest);
    if (ssid == nullptr || password == nullptr) { Serial.println("error syntax"); return; }
    replyOk(wifi_link::join(ssid, password));
}

void cmdForget() {
    wifi_link::forget();
    Serial.println("ok");
}

// "wifi connected <name> <address>", without any password.
void printWifi() {
    Serial.print(" | wifi ");
    switch (wifi_link::state()) {
        case wifi_link::STATE_CONNECTED:  Serial.print("connected");  break;
        case wifi_link::STATE_CONNECTING: Serial.print("connecting"); break;
        case wifi_link::STATE_AP:         Serial.print("setup");      break;
    }
    if (wifi_link::ssid()[0] != '\0')    Serial.printf(" \"%s\"", wifi_link::ssid());
    if (wifi_link::address()[0] != '\0') Serial.printf(" %s", wifi_link::address());
}

// zone <POSIX TZ line>
void cmdZone() {
    const char* tz = next();
    if (tz == nullptr || next() != nullptr) { Serial.println("error syntax"); return; }
    reply(settings::setTimeZone(tz));
}

// The local time and how old the last NTP answer is.
void printTime() {
    Serial.printf(" | zone %s | time ", settings::timeZone());
    time_source::LocalTime t;
    if (!time_source::now(&t)) { Serial.print("unknown"); return; }
    Serial.printf("%04u-%02u-%02u %02u:%02u:%02u", t.year, t.month, t.day, t.hour, t.minute, t.second);
    const uint32_t age = time_source::secondsSinceSync();
    if (age == 0xFFFFFFFF) Serial.print(", no answer yet");
    else                   Serial.printf(", synced %lu s ago", (unsigned long)age);
}

// "u <size> <crc>": reserves the image and switches poll() to raw bytes.
void cmdUpdate() {
    char* end;
    const char* sizeText = next();
    const char* crcText  = next();
    if (sizeText == nullptr || crcText == nullptr) { Serial.println("error syntax"); return; }
    const unsigned long size = strtoul(sizeText, &end, 10);
    if (*end != '\0') { Serial.println("error syntax"); return; }
    const unsigned long crc = strtoul(crcText, &end, 16);
    if (*end != '\0') { Serial.println("error syntax"); return; }

    switch (update_tx::prepare(uint32_t(size))) {
        case update_tx::OK:         break;
        case update_tx::ERR_SIZE:   Serial.println("error size");   return;
        case update_tx::ERR_MEMORY: Serial.println("error memory"); return;
        default:                    Serial.println("busy");         return;
    }
    updating    = true;
    receiving   = true;
    expectedCrc = uint32_t(crc);
    lastByteMs  = millis();
    shown       = update_tx::status();
    Serial.println("ready");   // the PC sends the bytes after this
}

// Reads image bytes until the image is complete or the PC goes silent.
void receiveImage() {
    uint8_t buf[256];
    while (Serial.available() > 0 && update_tx::missing() > 0) {
        const size_t n = Serial.readBytes(buf, min(size_t(Serial.available()), sizeof(buf)));
        update_tx::write(buf, n);
        lastByteMs = millis();
    }
    if (update_tx::missing() == 0) {
        receiving = false;
        if (update_tx::finish(expectedCrc) == update_tx::OK) {
            Serial.println("crc ok");
        } else {
            Serial.println("error crc");
            updating = false;
        }
        shown = {update_tx::PHASE_RECEIVING, 0};   // so "round 1/3" follows
    } else if (millis() - lastByteMs > UPLOAD_TIMEOUT_MS) {
        update_tx::cancel();
        Serial.println("error timeout");
        receiving = false;
        updating  = false;
    }
}

// One reply line for every step core 1 takes: rounds, install, done.
void reportProgress() {
    const update_tx::Status s = update_tx::status();
    if (s.phase == shown.phase && s.round == shown.round) return;
    shown = s;
    switch (s.phase) {
        case update_tx::PHASE_ROUNDS:  Serial.printf("round %u/%u\n", s.round, update_tx::ROUNDS); break;
        case update_tx::PHASE_INSTALL: Serial.println("install"); break;
        case update_tx::PHASE_IDLE:    Serial.println("done"); updating = false; break;
        default: break;   // PHASE_WAIT: silence, the result stays on the wall
    }
}

// rotation, brightness, repeat: one number each.
void cmdNumber(settings::Result (*set)(uint8_t)) {
    uint8_t value;
    if (!parseByte(next(), &value)) { Serial.println("error syntax"); return; }
    reply(set(value));
}

// All settings in one line, each written as the command that sets it, separated by " | ".
void cmdInfo() {
    const settings::Values& v = settings::get();
    Serial.printf("layout %s %s %s", v.orientation.rowsVertical ? "v" : "h",
                  v.orientation.row0Last ? "last" : "first", v.orientation.pos0Last ? "last" : "first");
    for (uint8_t i = 0; i < v.rowCount; i++) Serial.printf(" %u", v.rowLengths[i]);
    Serial.printf(" | rotation %u | brightness %u | repeat %u", v.rotation, v.brightnessPct, v.repeatS);
    Serial.printf(" | style %s", settings::digitStyle() == settings::STYLE_CLOSED ? "closed" : "mechanical");
    const settings::Transitions& t = settings::transitions();
    Serial.printf(" | kind %s", settings::kind() == settings::KIND_CHOREOGRAPHIES ? "choreographies" : "transitions");
    Serial.print(" | transitions");
    for (uint8_t i = 0; i < transitions::COUNT; i++) {
        if (t.ticked >> i & 1) Serial.printf(" %s", transitions::name(transitions::Transition(i)));
    }
    Serial.printf(" | change %u %u %u %s %u", t.durationS, t.feel.speedUp, t.feel.brake, transitions::name(t.feel.ending), t.feel.sizeDeg);
    const settings::Choreographies& c = settings::choreographies();
    Serial.print(" | choreographies");
    for (uint8_t i = 0; i < choreographies::COUNT; i++) {
        if (c.ticked >> i & 1) Serial.printf(" %s", choreographies::name(choreographies::Choreography(i)));
    }
    for (uint8_t i = 0; i < choreographies::COUNT; i++) {
        const settings::Dance& d = c.dances[i];
        Serial.printf(" | dance %s %u %u %u %u %s %u", choreographies::name(choreographies::Choreography(i)), d.durationS, d.holdS,
                      d.feel.speedUp, d.feel.brake, transitions::name(d.feel.ending), d.feel.sizeDeg);
    }
    char hands[7], back[7];
    color::toHex(settings::look().handColor, hands);
    color::toHex(settings::look().backColor, back);
    Serial.printf(" | look %s %s %u %u", hands, back, settings::look().lengthPct, settings::look().width);
    Serial.printf(" | gradient %s", color::name(settings::look().gradient));
    if (settings::look().gradient != color::GRADIENT_NONE) {
        color::toHex(settings::look().handColor2, hands);
        color::toHex(settings::look().backColor2, back);
        Serial.printf(" %s %s", hands, back);
    }
    const settings::Night& n = settings::night();
    Serial.printf(" | night %02u:%02u %02u:%02u %u %u | night %s", n.fromHour, n.fromMinute, n.toHour, n.toMinute,
                  n.brightnessPct, n.calm, n.on ? "on" : "off");
    printWifi();
    printTime();
    Serial.printf(" | signal %d dBm, channel %d, sends with %.1f dBm | free %u B, PSRAM %u B\n", int(WiFi.RSSI()), int(WiFi.channel()), WiFi.getTxPower() / 4.0,
                  unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)), unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
}

void runLine(char* text) {
    const char* cmd = strtok(text, " ");
    if (cmd == nullptr) return;   // empty line: no reply
    if (updating) { Serial.println("busy"); return; }

    if      (strcmp(cmd, "layout") == 0)     cmdLayout();
    else if (strcmp(cmd, "rotation") == 0)   cmdNumber(settings::setRotation);
    else if (strcmp(cmd, "brightness") == 0) cmdNumber(settings::setBrightness);
    else if (strcmp(cmd, "repeat") == 0)     cmdNumber(settings::setRepeat);
    else if (strcmp(cmd, "info") == 0)       cmdInfo();
    else if (strcmp(cmd, "wave") == 0)       cmdWave();
    else if (strcmp(cmd, "move") == 0)       cmdMove();
    else if (strcmp(cmd, "time") == 0)       cmdTime();
    else if (strcmp(cmd, "view") == 0)       cmdView();
    else if (strcmp(cmd, "style") == 0)      cmdStyle();
    else if (strcmp(cmd, "transitions") == 0) cmdTransitions();
    else if (strcmp(cmd, "change") == 0)     cmdChange();
    else if (strcmp(cmd, "choreographies") == 0) cmdChoreographies();
    else if (strcmp(cmd, "dance") == 0)      cmdDance();
    else if (strcmp(cmd, "kind") == 0)       cmdKind();
    else if (strcmp(cmd, "play") == 0)       cmdPlay();
    else if (strcmp(cmd, "look") == 0)       cmdLook();
    else if (strcmp(cmd, "gradient") == 0)   cmdGradient();
    else if (strcmp(cmd, "night") == 0)      cmdNight();
    else if (strcmp(cmd, "diag") == 0)       cmdDiag();
    else if (strcmp(cmd, "text") == 0)       cmdText();
    else if (strcmp(cmd, "clock") == 0)      cmdClock();
    else if (strcmp(cmd, "wifi") == 0)       cmdWifi();
    else if (strcmp(cmd, "forget") == 0)     cmdForget();
    else if (strcmp(cmd, "zone") == 0)       cmdZone();
    else if (strcmp(cmd, "u") == 0)          cmdUpdate();
    else                                     Serial.println("error unknown command");
}

}  // namespace

void begin() {
    // The default receive buffer (256 B) holds 22 ms of the image at 115200.
    // poll() reads every 1 ms, so it is enough: the RAM goes to the image.
    Serial.begin(115200);
    esp_log_level_set("*", ESP_LOG_NONE);   // libraries log to the same port: one reply line per command
}

void poll() {
    if (receiving) {
        receiveImage();
        return;
    }
    if (updating) reportProgress();
    while (Serial.available() > 0) {
        const char c = char(Serial.read());
        if (c == '\r') continue;               // Windows line ends
        if (c != '\n') {
            if (lineLen < MAX_LINE) line[lineLen++] = c;
            else                    overflow = true;
            continue;
        }
        line[lineLen] = '\0';
        if (overflow) Serial.println("error too long");
        else          runLine(line);
        lineLen  = 0;
        overflow = false;
    }
}

}  // namespace usb_cmd
