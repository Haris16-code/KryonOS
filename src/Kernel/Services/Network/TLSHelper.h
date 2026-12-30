#ifndef TLS_HELPER_H
#define TLS_HELPER_H

#include <Arduino.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>

class TLSHelper {
public:
    // Once at the start: where the encryption takes its memory from
    static void begin();

    // Configures WiFiClientSecure with permissive TLS, proper 30s timeout, and disables WiFi modem sleep
    static void configureTLS(WiFiClientSecure& client, const String& url);

    // Standardizes HTTPClient timeouts (connect + socket) and headers across OS services
    static void configureHTTP(HTTPClient& http, uint32_t timeoutMs = 30000);

    // Convenience helper to extract the hostname from a full URL.
    static String extractHost(const String& url);
};

// A connection that ends when an answer stops arriving. HTTPClient reads until connected() says no, and that stays true when the server or
// the WiFi is gone without a word: a page or an application then waited forever. The beginning of an answer has its own limit, setTimeout().
template <class Connection> class EndsWhenSilent : public Connection {
public:
    explicit EndsWhenSilent(uint32_t limitMs = 15000) : limitMs(limitMs) {}

    int available() override {
        int bytes = Connection::available();
        if (bytes > 0) {
            answering = true;
            lastDataMs = millis();
        }
        return bytes;
    }

    uint8_t connected() override {
        if (answering && available() <= 0 && millis() - lastDataMs > limitMs) {
            Serial.printf("[Network] Nothing arrived for %u s, the connection ends\n", (unsigned)(limitMs / 1000));
            answering = false;
            Connection::stop();
        }
        return Connection::connected();
    }

    size_t write(const uint8_t *data, size_t size) override { // the next request: its answer has not begun
        answering = false;
        return Connection::write(data, size);
    }

private:
    const uint32_t limitMs;
    uint32_t lastDataMs = 0;
    bool answering = false;
};

#endif // TLS_HELPER_H
