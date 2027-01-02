#include "settings.h"

#include <math.h>
#include <string.h>

namespace settings {

const Values DEFAULTS = {
    2, {2, 2},                 // layout [2, 2]
    {false, true, false},      // rows horizontal, row 0 at the bottom (the 2x2's wiring), pos 0 at the left
    1,                         // rotation 90 degrees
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
constexpr const char* NVS_KEY_LOOK  = "look";

Preferences nvs;
Values      current;
char        zone[MAX_TIME_ZONE + 1];
DigitStyle  style;
Transitions change;   // transitions()
Look        hands;    // look()
mailbox::GridPos shift{};   // setView(). Not in Values: never stored
uint16_t    changes = 0;   // revision()

// True if every value is in its range. Used for loaded values, which may come
// from an older firmware.
bool valid(const Values& v) {
    uint8_t w, h;
    return gridSize(v.rowLengths, v.rowCount, v.orientation.rowsVertical, &w, &h) == OK &&
           v.rotation <= 3 && v.brightnessPct <= 100 && v.repeatS >= 1 && v.repeatS <= 60;
}

bool valid(const Transitions& t) {
    return t.ticked != 0 && t.ticked < (1 << transitions::COUNT) && t.durationS >= MIN_DURATION_S && t.durationS <= MAX_DURATION_S &&
           t.feel.speedUp + t.feel.brake <= 100 && t.feel.ending <= mailbox::ENDING_BOUNCE &&
           t.feel.sizeDeg >= MIN_SIZE_DEG && t.feel.sizeDeg <= MAX_SIZE_DEG;
}

bool valid(const Look& l) {
    return l.lengthPct >= 30 && l.lengthPct <= 100 && l.width >= 2 && l.width <= 20;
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
    hands   = load(NVS_KEY_LOOK, DEFAULT_LOOK);
    if (!nvs.isKey(NVS_KEY_ZONE) || nvs.getString(NVS_KEY_ZONE, zone, sizeof(zone)) == 0 || !validZone(zone)) {
        strlcpy(zone, DEFAULT_TIME_ZONE, sizeof(zone));
    }
    style = nvs.getUChar(NVS_KEY_STYLE, STYLE_MECHANICAL) == STYLE_CLOSED ? STYLE_CLOSED : STYLE_MECHANICAL;
    writeMailbox();
}

Result setLayout(const uint8_t* rowLengths, uint8_t rowCount) {
    Values v = current;
    uint8_t w, h;
    const Result r = gridSize(rowLengths, rowCount, v.orientation.rowsVertical, &w, &h);
    if (r != OK) return r;
    memset(v.rowLengths, 0, sizeof(v.rowLengths));
    memcpy(v.rowLengths, rowLengths, rowCount);
    v.rowCount = rowCount;
    shift = {};
    return apply(v);
}

Result setOrientation(const mailbox::Orientation& orientation) {
    Values v = current;
    v.orientation = orientation;
    shift = {};
    return apply(v);   // swapping width and height never changes the number of positions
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

Result             setTransitions(const Transitions& t) { return storeIfNew(NVS_KEY_TRANSITIONS, change, t); }
const Transitions& transitions()                        { return change; }

Result      setLook(const Look& l) { return storeIfNew(NVS_KEY_LOOK, hands, l); }
const Look& look()                 { return hands; }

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
