#pragma once
#include <WebServer.h>

// The web server of arduino-esp32, without its worst habit: it serves one
// connection at a time and waits up to 5 s for one that says nothing. Browsers
// like to open such a connection in advance. Everyone else then had to wait.
//
// This one takes in several connections and serves the first one that has sent
// something. Everything else is unchanged: still one request at a time, inside
// handleClient(), so still no locks.

namespace http_server {

class Server : public WebServer {
public:
    explicit Server(int port) : WebServer(port) {}
    void handleClient() override;   // at most one request. Never waits for a silent connection

private:
    static constexpr uint8_t  PLACES     = 5;       // more than a browser opens in advance. One socket each
    static constexpr uint32_t PATIENCE_MS = 15000;  // then a silent connection is closed

    struct Waiting {
        NetworkClient client;
        uint32_t      sinceMs = 0;
        bool          used    = false;
    };
    Waiting waiting[PLACES];

    void takeIn();
};

}  // namespace http_server
