#include "wifi_link.h"

#include <string.h>
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>

namespace wifi_link {

namespace {

constexpr const char* AP_NAME       = "Kaleidoclock";
constexpr const char* HOST_NAME     = "kaleidoclock";   // name in the router's list
constexpr const char* NVS_NAMESPACE = "wifi";

// Every attempt searches all channels, and the AP pauses meanwhile. So with an
// open AP the attempts are rarer, and there are none while a phone is joined.
// Except after join(): then the phone waits for the result.
constexpr uint32_t RETRY_MS         = 15000;
constexpr uint32_t RETRY_WITH_AP_MS = 60000;
constexpr uint32_t RETRY_JOIN_MS    = 12000;   // after join(): the user is waiting

char network[MAX_SSID + 1]           = "";   // the stored network
char networkPassword[MAX_PASSWORD + 1] = "";
char ownPassword[AP_PASSWORD_LEN + 1]  = "";   // of the AP
char ownAddress[16]                    = "";   // "255.255.255.255"

bool     connected     = false;   // as of the last poll()
bool     everConnected = false;   // since power-on
bool     apIsOpen      = false;
bool     joining       = false;   // join() was called and has not worked yet
uint32_t startMs       = 0;       // begin()
uint32_t joinMs        = 0;       // the last join()
uint32_t attemptMs     = 0;       // the last attempt to connect
uint32_t connectedMs   = 0;       // since when `connected` is true

void store(const char* key, const char* value) {
    Preferences nvs;
    nvs.begin(NVS_NAMESPACE, false);
    nvs.putString(key, value);
    nvs.end();
}

void load() {
    Preferences nvs;
    nvs.begin(NVS_NAMESPACE, false);   // not read-only: that fails on a new clock
    if (nvs.isKey("ssid"))     nvs.getString("ssid", network, sizeof(network));
    if (nvs.isKey("password")) nvs.getString("password", networkPassword, sizeof(networkPassword));
    if (nvs.isKey("ap"))       nvs.getString("ap", ownPassword, sizeof(ownPassword));
    nvs.end();
}

// Call with the radio on: only then esp_random() is truly random.
void makeOwnPassword() {
    // Without l o 0 1, which look alike, and without m w: too wide for the display.
    constexpr char CHARS[] = "abcdefghijknpqrstuvxyz23456789";
    constexpr uint8_t COUNT = sizeof(CHARS) - 1;
    for (uint8_t i = 0; i < AP_PASSWORD_LEN; i++) ownPassword[i] = CHARS[esp_random() % COUNT];
    ownPassword[AP_PASSWORD_LEN] = '\0';
    store("ap", ownPassword);
}

// 15 dBm instead of 19.5. At full power the classic ESP32 loses more and more
// packets after about a minute of the live view, up to all of them (measured,
// tests/README.md). Again and again: the radio ignores the value while it
// starts, and can go back to full power later.
void keepPower(uint32_t nowMs) {
    static uint32_t lastMs = 0;
    if (nowMs - lastMs < 1000) return;
    lastMs = nowMs;
    if (WiFi.getTxPower() != WIFI_POWER_15dBm) WiFi.setTxPower(WIFI_POWER_15dBm);
}

void attempt() {
    attemptMs = millis();
    WiFi.disconnect();   // ends a running attempt: a new one is refused otherwise
    WiFi.begin(network, networkPassword[0] != '\0' ? networkPassword : nullptr);
}

void openAp() {
    if (apIsOpen) return;
    WiFi.mode(WIFI_AP_STA);
    apIsOpen = WiFi.softAP(AP_NAME, ownPassword);
}

void closeAp() {
    WiFi.softAPdisconnect(true);   // true: back to WIFI_STA
    apIsOpen = false;
}

// Notices when the connection comes or goes.
void readConnection(uint32_t nowMs) {
    const bool now = WiFi.status() == WL_CONNECTED;
    if (now == connected) return;
    connected = now;
    if (connected) {
        everConnected = true;
        joining       = false;
        connectedMs   = nowMs;
        strlcpy(ownAddress, WiFi.localIP().toString().c_str(), sizeof(ownAddress));
    } else {
        ownAddress[0] = '\0';
    }
}

// The table in the header.
bool apNeeded(uint32_t nowMs) {
    if (network[0] == '\0') return true;
    if (joining) return nowMs - joinMs >= JOIN_TIMEOUT_MS;
    return !everConnected && nowMs - startMs >= AP_AFTER_MS;
}

bool attemptDue(uint32_t nowMs) {
    if (network[0] == '\0') return false;
    if (WiFi.scanComplete() == WIFI_SCAN_RUNNING) return false;   // an attempt would end the scan
    if (joining && nowMs - joinMs < JOIN_TIMEOUT_MS) return nowMs - attemptMs >= RETRY_JOIN_MS;
    if (!apIsOpen) return nowMs - attemptMs >= RETRY_MS;
    return nowMs - attemptMs >= RETRY_WITH_AP_MS && WiFi.softAPgetStationNum() == 0;
}

}  // namespace

void begin() {
    startMs = millis();
    load();
    WiFi.persistent(false);         // the library would store the network a second time
    WiFi.setHostname(HOST_NAME);    // before mode()
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);           // power saving delays every answer by ~70 ms
    WiFi.setAutoReconnect(false);   // poll() does it
    if (ownPassword[0] == '\0') makeOwnPassword();
    if (network[0] != '\0') attempt();
}

void poll() {
    const uint32_t nowMs = millis();
    keepPower(nowMs);
    readConnection(nowMs);
    if (connected) {
        if (apIsOpen && nowMs - connectedMs >= AP_LINGER_MS) closeAp();
        return;
    }
    if (apNeeded(nowMs)) openAp();
    if (attemptDue(nowMs)) attempt();
}

State state() {
    if (connected) return STATE_CONNECTED;
    return apIsOpen ? STATE_AP : STATE_CONNECTING;
}

bool apOpen() { return apIsOpen; }

bool join(const char* ssid, const char* password) {
    const size_t ssidLen     = strlen(ssid);
    const size_t passwordLen = strlen(password);
    if (ssidLen == 0 || ssidLen > MAX_SSID) return false;
    if (passwordLen != 0 && (passwordLen < MIN_PASSWORD || passwordLen > MAX_PASSWORD)) return false;

    strlcpy(network, ssid, sizeof(network));
    strlcpy(networkPassword, password, sizeof(networkPassword));
    store("ssid", network);
    store("password", networkPassword);

    WiFi.disconnect(false, false, 1000);   // wait until the old network is gone,
    readConnection(millis());              // or poll() takes it for the new one
    joining = true;
    joinMs  = millis();
    attempt();
    return true;
}

void forget() {
    network[0]         = '\0';
    networkPassword[0] = '\0';
    Preferences nvs;
    nvs.begin(NVS_NAMESPACE, false);
    nvs.remove("ssid");
    nvs.remove("password");   // the AP password stays: it belongs to the clock
    nvs.end();
    joining = false;
    WiFi.disconnect(false, false, 1000);
}   // the next poll() opens the AP

const char* ssid()       { return network; }
const char* apName()     { return AP_NAME; }
const char* apPassword() { return ownPassword; }
const char* address()    { return ownAddress; }

}  // namespace wifi_link
