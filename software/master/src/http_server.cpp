#include "http_server.h"

#include <Arduino.h>

namespace http_server {

// New connections into the free places. All taken: the longest silent one goes.
void Server::takeIn() {
    while (_server.hasClient()) {
        Waiting* place = &waiting[0];
        for (Waiting& w : waiting) {
            if (!w.used) { place = &w; break; }
            if (int32_t(w.sinceMs - place->sinceMs) < 0) place = &w;
        }
        place->client  = _server.accept();
        place->sinceMs = millis();
        place->used    = true;
    }
}

void Server::handleClient() {
    takeIn();
    for (Waiting& w : waiting) {
        if (!w.used) continue;
        if (w.client.available() > 0) {
            _currentClient = w.client;
            w.client       = NetworkClient();
            w.used         = false;
            _currentStatus = HC_WAIT_READ;
            _statusChange  = millis();
            WebServer::handleClient();
            return;
        }
        if (!w.client.connected() || millis() - w.sinceMs > PATIENCE_MS) {
            w.client = NetworkClient();   // closes it
            w.used   = false;
        }
    }
}

}  // namespace http_server
