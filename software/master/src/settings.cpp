#include "settings.h"

#include <math.h>
#include <string.h>

namespace settings {

const Values DEFAULTS = {
    8, {3, 3, 3, 3, 3, 3, 3, 3},
    {true, false, false},      // the rows run down, row 0 at the left, pos 0 at the top
    0,                         // rotation
    70,                        // brightness %
    5                          // P in seconds
};

// --- No hardware ---

Result gridSize(const uint8_t* rowLengths, uint8_t rowCount, bool rowsVertical,
                uint8_t* width, uint8_t* height) {
    if (rowCount == 0 || rowCount > protocol::MAX_ADDR_ROWS) return ERR_RANGE;

    uint8_t longest = 0;
    for (uint8_t i = 0; i < rowCount; i++) {
        if (rowLengths[i] == 0) return ERR_RANGE;
        if (rowLengths[i] > longest) longest = rowLengths[i];
    }
    if (unsigned(longest) * rowCount > mailbox::MAX_GRID) return ERR_TOO_BIG;

    *width  = rowsVertical ? rowCount : longest;
    *height = rowsVertical ? longest  : rowCount;
    return OK;
}

bool isSize(uint8_t width, uint8_t height) {
    constexpr uint8_t SIZES[][2] = {{8, 3}, {6, 8}, {12, 6}, {6, 12}};
    for (const auto& s : SIZES) {
        if (width == s[0] && height == s[1]) return true;
    }
    return false;
}

bool isNight(const Night& n, uint8_t hour, uint8_t minute) {
    const uint16_t now = hour * 60 + minute, from = n.fromHour * 60 + n.fromMinute, to = n.toHour * 60 + n.toMinute;
    return from <= to ? now >= from && now < to : now >= from || now < to;
}

uint8_t brightnessToDuty(uint8_t pct) {
    if (pct > 100) pct = 100;
    const uint8_t duty = uint8_t(lroundf(powf(pct / 100.0f, 2.2f) * 255.0f));
    // 1 % would round to 0, which is off. Anything above 0 % stays visible.
    return (pct > 0 && duty == 0) ? 1 : duty;
}

mailbox::Settings toMailbox(const Values& v) {
    mailbox::Settings s{};
    s.rowCount = v.rowCount;
    memcpy(s.rowLengths, v.rowLengths, v.rowCount);
    s.orientation = v.orientation;
    gridSize(v.rowLengths, v.rowCount, v.orientation.rowsVertical, &s.gridWidth, &s.gridHeight);
    s.display.rotation   = v.rotation;
    s.display.brightness = brightnessToDuty(v.brightnessPct);
    s.repeatS = v.repeatS;
    return s;
}

}  // namespace settings

// --- NVS and mailbox: only on the ESP32. The native unit tests build the part above ---
#if defined(ARDUINO)
#include <Preferences.h>

namespace settings {

namespace {

// NVS keeps the whole Values struct as one entry. If a later firmware changes
// the struct, the stored size no longer matches and the defaults are used.
constexpr const char* NVS_NAMESPACE = "clock72";
constexpr const char* NVS_KEY       = "values";
constexpr const char* NVS_KEY_ZONE  = "zone";
constexpr const char* NVS_KEY_STYLE = "style";
constexpr const char* NVS_KEY_TRANSITIONS = "transitions";
constexpr const char* NVS_KEY_CHOREOGRAPHIES = "choreos";   // 15 characters at most
constexpr const char* NVS_KEY_KIND  = "kind";
constexpr const char* NVS_KEY_LOOK  = "look";
constexpr const char* NVS_KEY_NIGHT = "night";

Preferences nvs;
Values      current;
char        zone[MAX_TIME_ZONE + 1];
DigitStyle  style;
Transitions change;   // transitions()
Choreographies dance; // choreographies()
Kind        what;     // kind()
Look        hands;    // look()
Night       dark;     // night()
bool        dim = false;    // setDimmed()
mailbox::GridPos shift{};   // setView(). Not in Values: never stored
uint16_t    changes = 0;   // revision()

// True if every value is in its range. Used for loaded values, which may come
// from an older firmware.
bool valid(const Values& v) {
    uint8_t w, h;
    return gridSize(v.rowLengths, v.rowCount, v.orientation.rowsVertical, &w, &h) == OK && isSize(w, h) &&
           v.rotation <= 3 && v.brightnessPct <= 100 && v.repeatS >= 1 && v.repeatS <= 60;
}

bool valid(const mailbox::Feel& f) {
    return f.speedUp + f.brake <= 100 && f.ending <= mailbox::ENDING_BOUNCE &&
           f.sizeDeg >= MIN_SIZE_DEG && f.sizeDeg <= MAX_SIZE_DEG;
}

bool valid(const Transitions& t) {
    return t.ticked != 0 && t.ticked < (1 << transitions::COUNT) && t.durationS >= MIN_DURATION_S &&
           t.durationS <= MAX_DURATION_S && valid(t.feel);
}

bool valid(const Dance& d) {
    return d.durationS >= MIN_CHOREOGRAPHY_S && d.durationS <= MAX_CHOREOGRAPHY_S && d.holdS <= MAX_HOLD_S &&
           valid(d.feel) && d.feel.speedUp + d.feel.brake <= ::choreographies::MAX_RAMPS_PCT;
}

bool valid(const Choreographies& c) {
    for (const Dance& d : c.dances) {
        if (!valid(d)) return false;
    }
    return c.ticked != 0 && c.ticked < (1 << choreographies::COUNT);
}

bool valid(const Night& n) {
    return n.on <= 1 && n.calm <= 1 && n.fromHour < 24 && n.toHour < 24 && n.fromMinute < 60 && n.toMinute < 60 &&
           n.brightnessPct <= 100 && (n.fromHour != n.toHour || n.fromMinute != n.toMinute);
}

bool valid(const Look& l) {
    return l.lengthPct >= 30 && l.lengthPct <= 100 && l.width >= 2 && l.width <= 20 &&
           l.gradient <= color::GRADIENT_CENTRE;
}

// Loads one struct from its own key, or `fallback` if it is missing, has another
// size or a value outside its range.
template <typename T>
T load(const char* key, const T& fallback) {
    T loaded{};
    const bool found = nvs.getBytesLength(key) == sizeof(T) &&
                       nvs.getBytes(key, &loaded, sizeof(T)) == sizeof(T);
    return (found && valid(loaded)) ? loaded : fallback;
}

// Checks and stores one struct. Unchanged: no flash write.
template <typename T>
Result storeIfNew(const char* key, T& target, const T& value) {
    if (!valid(value)) return ERR_RANGE;
    if (memcmp(&target, &value, sizeof(T)) == 0) return OK;   // no padding: only bytes
    target = value;
    changes++;
    nvs.putBytes(key, &target, sizeof(T));
    return OK;
}

bool validZone(const char* tz) {
    const size_t len = strlen(tz);
    return len > 0 && len <= MAX_TIME_ZONE && strchr(tz, ' ') == nullptr;
}

void writeMailbox() {
    mailbox::Settings s = toMailbox(current);
    s.viewX = shift.x;
    s.viewY = shift.y;
    if (dim) s.display.brightness = brightnessToDuty(dark.brightnessPct);
    mailbox::setSettings(s);
}

// Makes `v` the current values: NVS, then the mailbox. Skips both if nothing
// changed, so a repeated command neither wears the flash nor pauses the cores.
// Values has no padding bytes (only uint8_t and bool), so memcmp is exact.
Result apply(const Values& v) {
    if (memcmp(&v, &current, sizeof(Values)) == 0) return OK;
    current = v;
    changes++;
    nvs.putBytes(NVS_KEY, &current, sizeof(current));
    writeMailbox();
    return OK;
}

}  // namespace

void begin() {
    nvs.begin(NVS_NAMESPACE, false);
    current = load(NVS_KEY, DEFAULTS);
    change  = load(NVS_KEY_TRANSITIONS, DEFAULT_TRANSITIONS);
    dance   = load(NVS_KEY_CHOREOGRAPHIES, DEFAULT_CHOREOGRAPHIES);
    what    = nvs.getUChar(NVS_KEY_KIND, KIND_TRANSITIONS) == KIND_CHOREOGRAPHIES ? KIND_CHOREOGRAPHIES : KIND_TRANSITIONS;
    hands   = load(NVS_KEY_LOOK, DEFAULT_LOOK);
    dark    = load(NVS_KEY_NIGHT, DEFAULT_NIGHT);
    if (!nvs.isKey(NVS_KEY_ZONE) || nvs.getString(NVS_KEY_ZONE, zone, sizeof(zone)) == 0 || !validZone(zone)) {
        strlcpy(zone, DEFAULT_TIME_ZONE, sizeof(zone));
    }
    style = nvs.getUChar(NVS_KEY_STYLE, STYLE_MECHANICAL) == STYLE_CLOSED ? STYLE_CLOSED : STYLE_MECHANICAL;
    writeMailbox();
}

Result setLayout(const uint8_t* rowLengths, uint8_t rowCount, const mailbox::Orientation& orientation) {
    Values v = current;
    uint8_t w, h;
    const Result r = gridSize(rowLengths, rowCount, orientation.rowsVertical, &w, &h);
    if (r != OK) return r;
    if (!isSize(w, h)) return ERR_SIZE;
    memset(v.rowLengths, 0, sizeof(v.rowLengths));
    memcpy(v.rowLengths, rowLengths, rowCount);
    v.rowCount    = rowCount;
    v.orientation = orientation;
    shift = {};
    return apply(v);
}

Result setDigitStyle(DigitStyle newStyle) {
    if (newStyle > STYLE_CLOSED) return ERR_RANGE;
    if (newStyle == style) return OK;
    style = newStyle;
    changes++;
    nvs.putUChar(NVS_KEY_STYLE, style);
    return OK;
}

DigitStyle digitStyle() { return style; }

Result setKind(Kind newKind) {
    if (newKind > KIND_CHOREOGRAPHIES) return ERR_RANGE;
    if (newKind == what) return OK;
    what = newKind;
    changes++;
    nvs.putUChar(NVS_KEY_KIND, what);
    return OK;
}

Kind kind() { return what; }

Result                setChoreographies(const Choreographies& c) { return storeIfNew(NVS_KEY_CHOREOGRAPHIES, dance, c); }
const Choreographies& choreographies()                           { return dance; }

Result             setTransitions(const Transitions& t) { return storeIfNew(NVS_KEY_TRANSITIONS, change, t); }
const Transitions& transitions()                        { return change; }

Result      setLook(const Look& l) { return storeIfNew(NVS_KEY_LOOK, hands, l); }
const Look& look()                 { return hands; }

Result setNight(const Night& n) {
    const Result r = storeIfNew(NVS_KEY_NIGHT, dark, n);
    if (r == OK && dim) writeMailbox();
    return r;
}
const Night& night() { return dark; }

void setDimmed(bool dimmed) {
    if (dimmed == dim) return;
    dim = dimmed;
    writeMailbox();
}

Result setView(mailbox::GridPos topLeft) {
    if (!onGrid(topLeft)) return ERR_RANGE;
    shift = topLeft;
    changes++;
    writeMailbox();
    return OK;
}

mailbox::GridPos view() { return shift; }

Result setRotation(uint8_t rotation) {
    if (rotation > 3) return ERR_RANGE;
    Values v = current;
    v.rotation = rotation;
    return apply(v);
}

Result setBrightness(uint8_t pct) {
    if (pct > 100) return ERR_RANGE;
    Values v = current;
    v.brightnessPct = pct;
    return apply(v);
}

Result setRepeat(uint8_t seconds) {
    if (seconds < 1 || seconds > 60) return ERR_RANGE;
    Values v = current;
    v.repeatS = seconds;
    return apply(v);
}

Result setTimeZone(const char* posixTz) {
    if (!validZone(posixTz)) return ERR_RANGE;
    if (strcmp(posixTz, zone) == 0) return OK;   // unchanged: no flash write
    strlcpy(zone, posixTz, sizeof(zone));
    changes++;
    nvs.putString(NVS_KEY_ZONE, zone);
    return OK;
}

const char* timeZone() {
    return zone;
}

const Values& get() {
    return current;
}

uint16_t revision() { return changes; }

bool onGrid(mailbox::GridPos pos) {
    uint8_t w, h;
    if (gridSize(current.rowLengths, current.rowCount, current.orientation.rowsVertical, &w, &h) != OK) {
        return false;
    }
    return pos.x < w && pos.y < h;
}

}  // namespace settings

#endif  // ARDUINO
