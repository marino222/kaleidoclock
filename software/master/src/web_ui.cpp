#include "web_ui.h"

#include <Arduino.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include "clock_engine.h"
#include "http_server.h"
#include "master_update.h"
#include "night_mode.h"
#include "replica.h"
#include "settings.h"
#include "time_source.h"
#include "web_api.h"
#include "wifi_link.h"

// The page, built from web/ by tools/gzip_web.py, and its version.
extern const char PAGE[]     asm("_binary__pio_web_index_html_gz_start");
extern const char PAGE_END[] asm("_binary__pio_web_index_html_gz_end");
extern const char VERSION[]  asm("_binary__pio_web_version_txt_start");   // ends with 0

namespace web_ui {

namespace {

constexpr const char* HOST_NAME    = "kaleidoclock";     // http://kaleidoclock.local
constexpr const char* PASSWORD_HEADER = "X-Password";   // master update only
constexpr uint8_t     MAX_NETWORKS = 20;

// join(), forget() and a reboot cut the connection the request came over. So the answer
// goes out first, and the action follows this much later.
constexpr uint32_t ACTION_DELAY_MS = 300;

enum Action : uint8_t { ACTION_NONE, ACTION_JOIN, ACTION_FORGET, ACTION_REBOOT };

http_server::Server server(80);
DNSServer dns;
bool      dnsRuns  = false;
Action    action   = ACTION_NONE;
uint32_t  actionMs = 0;
String    joinSsid;
String    joinPassword;

// `text` as a JSON string with its quotes. Network names come from strangers:
// they may contain quotes and control characters.
String quoted(const char* text) {
    String out = "\"";
    for (; *text != '\0'; text++) {
        const char c = *text;
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (uint8_t(c) < 0x20) { char hex[7]; snprintf(hex, sizeof(hex), "\\u%04x", c); out += hex; }
        else out += c;
    }
    return out + '"';
}

void sendJson(const String& json) {
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", json);
}

// --- GET ---

// The browser keeps the page and shows it without asking. So it is there at
// once, however bad the reception. /api/state tells it the version of the
// firmware's page: if that is another one, it loads itself again.
void getPage() {
    const String tag = String('"') + VERSION + '"';
    server.sendHeader("Cache-Control", "max-age=31536000");
    server.sendHeader("ETag", tag);
    if (server.header("If-None-Match") == tag) { server.send(304); return; }
    server.sendHeader("Content-Encoding", "gzip");
    server.send_P(200, "text/html; charset=utf-8", PAGE, PAGE_END - PAGE);
}

const char* stateName() {
    switch (wifi_link::state()) {
        case wifi_link::STATE_CONNECTED: return "connected";
        case wifi_link::STATE_AP:        return "setup";
        default:                         return "connecting";
    }
}

void getState() {
    String json = "{\"page\":\"";
    json += VERSION;
    json += "\",\"wifi\":\"";
    json += stateName();
    json += "\",\"ap\":";
    json += wifi_link::apOpen() ? "true" : "false";
    json += ",\"ssid\":" + quoted(wifi_link::ssid());
    json += ",\"address\":" + quoted(wifi_link::address());
    json += ",\"zone\":" + quoted(settings::timeZone());
    json += ",\"test\":" + quoted(clock_engine::test());
    json += ",\"night\":";
    json += night_mode::isNight() ? "true" : "false";
    time_source::LocalTime t;
    if (time_source::now(&t)) {
        char text[32];
        snprintf(text, sizeof(text), "%04u-%02u-%02u %02u:%02u:%02u", t.year, t.month, t.day, t.hour, t.minute, t.second);
        json += ",\"time\":" + quoted(text);
    } else {
        json += ",\"time\":null";
    }
    sendJson(json + "}");
}

void getLive() {
    if (replica::addViewer(server.client())) return;   // replica answers and keeps the connection
    server.send(503, "text/plain", "too many pages are open\n");
}

// True if an earlier, stronger entry has the same name: several routers can
// span one network. The scan result is sorted by strength.
bool listedBefore(int i) {
    for (int k = 0; k < i; k++) {
        if (WiFi.SSID(k) == WiFi.SSID(i)) return true;
    }
    return false;
}

// Starts a scan, or answers with its result. The page asks until it is there.
void getScan() {
    const int found = WiFi.scanComplete();
    if (found < 0) {
        if (found != WIFI_SCAN_RUNNING) WiFi.scanNetworks(true);   // true: in the background
        sendJson("{\"running\":true}");
        return;
    }
    String json = "{\"networks\":[";
    uint8_t listed = 0;
    for (int i = 0; i < found && listed < MAX_NETWORKS; i++) {
        if (WiFi.SSID(i).isEmpty() || listedBefore(i)) continue;   // empty: a hidden network
        if (listed++ > 0) json += ',';
        json += "{\"ssid\":" + quoted(WiFi.SSID(i).c_str());
        json += WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? ",\"open\":true}" : ",\"open\":false}";
    }
    WiFi.scanDelete();   // the next request scans again
    sendJson(json + "]}");
}

// --- POST ---

void answer(bool ok) { server.send(ok ? 200 : 400, "text/plain", ok ? "ok" : "error"); }

void later(Action a) {
    action   = a;
    actionMs = millis();
}

void postWifi() {
    if (!web_api::fromOurPage(server)) return;
    joinSsid     = server.arg("ssid");
    joinPassword = server.arg("password");
    const size_t len = joinPassword.length();
    const bool   ok  = joinSsid.length() > 0 && joinSsid.length() <= wifi_link::MAX_SSID &&
                       (len == 0 || (len >= wifi_link::MIN_PASSWORD && len <= wifi_link::MAX_PASSWORD));
    answer(ok);
    if (ok) later(ACTION_JOIN);
}

void postForget() {
    if (!web_api::fromOurPage(server)) return;
    answer(true);
    later(ACTION_FORGET);
}

void postZone() {
    if (!web_api::fromOurPage(server)) return;
    answer(settings::setTimeZone(server.arg("zone").c_str()) == settings::OK);
}

// The server calls this for every piece of the image, before postUpdate().
// The whole upload runs inside one server.handleClient().
void receiveUpdate() {
    HTTPRaw& raw = server.raw();
    switch (raw.status) {
        case RAW_START:
            if (server.hasHeader(web_api::OWN_HEADER)) {
                master_update::begin(server.header(PASSWORD_HEADER).c_str(), server.clientContentLength());
            }
            break;
        case RAW_WRITE:   master_update::write(raw.buf, raw.currentSize); break;
        case RAW_ABORTED: master_update::cancel(); break;
        default:          break;
    }
}

void postUpdate() {
    if (!web_api::fromOurPage(server)) return;
    if (!master_update::finish()) {
        server.send(400, "text/plain", String("error: ") + master_update::error() + "\n");
        return;
    }
    server.send(200, "text/plain", "ok, restarting\n");
    later(ACTION_REBOOT);
}

// Every other address. With the AP open: to the page. Phones ask for a known
// address to test for internet, and open the sign-in page when they end up here.
void other() {
    if (!wifi_link::apOpen()) { server.send(404, "text/plain", "not found"); return; }
    server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/");
    server.send(302, "text/plain", "");
}

void runAction() {
    if (action == ACTION_NONE || millis() - actionMs < ACTION_DELAY_MS) return;
    const Action a = action;
    action = ACTION_NONE;
    if (a == ACTION_REBOOT) ESP.restart();
    if (a == ACTION_FORGET) wifi_link::forget();
    if (a == ACTION_JOIN) {
        wifi_link::join(joinSsid.c_str(), joinPassword.c_str());
        joinPassword = "";
    }
}

// The DNS server runs exactly as long as the AP is open.
void switchDns() {
    if (wifi_link::apOpen() == dnsRuns) return;
    dnsRuns = !dnsRuns;
    if (dnsRuns) dns.start(53, "*", WiFi.softAPIP());
    else         dns.stop();
}

}  // namespace

void begin() {
    server.on("/", HTTP_GET, getPage);
    server.on("/api/state", HTTP_GET, getState);
    server.on("/api/scan", HTTP_GET, getScan);
    server.on("/api/live", HTTP_GET, getLive);
    server.on("/api/wifi", HTTP_POST, postWifi);
    server.on("/api/forget", HTTP_POST, postForget);
    server.on("/api/zone", HTTP_POST, postZone);
    server.on("/api/update", HTTP_POST, postUpdate, receiveUpdate);
    web_api::begin(server);
    server.onNotFound(other);
    const char* headers[] = {web_api::OWN_HEADER, PASSWORD_HEADER, "If-None-Match"};
    server.collectHeaders(headers, 3);
    server.enableDelay(false);   // the control task has its own pause
    server.begin();
    if (MDNS.begin(HOST_NAME)) MDNS.addService("http", "tcp", 80);
}

void poll() {
    switchDns();
    server.handleClient();
    runAction();
}

}  // namespace web_ui
