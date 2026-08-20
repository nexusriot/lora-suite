#include "uplink.h"
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <cstring>
#include "storage.h"
#include "../proto/mqtt.h"
#include "../shell/context.h"

namespace ls {
namespace uplink {

static Config    s_cfg;
static bool      s_enabled = false;
static State     s_state = UP_OFF;
static WiFiClient s_sock;
static uint32_t  s_nextAttempt = 0;
static uint32_t  s_stateSince = 0;
static uint32_t  s_lastPing = 0;
static uint32_t  s_sent = 0, s_dropped = 0;
static uint8_t   s_lastErr = 0;
static uint8_t   s_failures = 0;

// Publication ring. Sized so a burst of traffic during a reconnect is buffered
// rather than lost, without pretending we can hold an unbounded backlog.
static const size_t QUEUE_SLOTS = 16;
static const size_t QUEUE_LINE_MAX = 240;
static char   s_ring[QUEUE_SLOTS][QUEUE_LINE_MAX];
static size_t s_head = 0, s_count = 0;

static const uint32_t WIFI_TIMEOUT_MS = 12000;
static const uint32_t MQTT_TIMEOUT_MS = 6000;
static const uint32_t KEEPALIVE_S     = 60;

void begin(const Config& cfg) { s_cfg = cfg; }

bool enabled() { return s_enabled; }
State state() { return s_state; }
uint32_t sent() { return s_sent; }
uint32_t dropped() { return s_dropped; }
uint8_t lastError() { return s_lastErr; }

const char* stateName() {
  switch (s_state) {
    case UP_OFF:     return "off";
    case UP_WIFI:    return "wifi...";
    case UP_TCP:     return "broker...";
    case UP_MQTT:    return "mqtt...";
    case UP_READY:   return "READY";
    default:         return "retry";
  }
}

static void toState(State s) { s_state = s; s_stateSince = millis(); }

static void teardown() {
  if (s_sock.connected()) {
    uint8_t b[4];
    size_t n = mqttEncodeDisconnect(b, sizeof(b));
    if (n) s_sock.write(b, n);
  }
  s_sock.stop();
  WiFi.disconnect(true, true);
  WiFi.mode(WIFI_OFF);
}

void enable(bool on) {
  if (on == s_enabled) return;
  // Turning WiFi on to reach a broker that was never configured just burns power
  // in a connect/backoff cycle; refuse instead, so the UI can say why.
  if (on && !s_cfg.host[0]) return;
  s_enabled = on;
  if (on) {
    s_failures = 0;
    s_lastErr = 0;
    toState(UP_WIFI);
    s_nextAttempt = 0;
  } else {
    teardown();
    toState(UP_OFF);
  }
}

bool publish(const char* line) {
  if (!s_enabled || !line) return false;
  if (s_count == QUEUE_SLOTS) { s_dropped++; return false; }
  size_t idx = (s_head + s_count) % QUEUE_SLOTS;
  std::strncpy(s_ring[idx], line, QUEUE_LINE_MAX - 1);
  s_ring[idx][QUEUE_LINE_MAX - 1] = 0;
  s_count++;
  return true;
}

// Exponential-ish backoff so a misconfigured broker doesn't hammer the radio and
// the battery; capped so it still recovers on its own.
static void fail() {
  teardown();
  if (s_failures < 6) s_failures++;
  uint32_t wait = 5000u * (1u << (s_failures - 1));
  if (wait > 120000u) wait = 120000u;
  s_nextAttempt = millis() + wait;
  toState(UP_BACKOFF);
}

static void stepWifi() {
  if (WiFi.status() == WL_CONNECTED) { toState(UP_TCP); return; }
  if (millis() - s_stateSince > WIFI_TIMEOUT_MS) { fail(); return; }
  if (WiFi.getMode() == WIFI_OFF) {
    char ssid[33] = {0}, pass[65] = {0};
    if (ctx.store) ctx.store->loadWifi(ssid, sizeof(ssid), pass, sizeof(pass));
    if (!ssid[0]) { fail(); return; }          // nothing configured: back off, don't spin
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, pass[0] ? pass : nullptr);
  }
}

static void stepTcp() {
  if (!s_cfg.host[0]) { fail(); return; }
  // WiFiClient::connect blocks, so give it a short timeout and treat a miss as a
  // failure rather than stalling the main loop (and with it the LoRa RX drain).
  if (!s_sock.connect(s_cfg.host, s_cfg.port, 2000)) { fail(); return; }

  char clientId[24];
  std::snprintf(clientId, sizeof(clientId), "lora-%04X", ctx.myAddr);
  uint8_t pkt[192];
  size_t n = mqttEncodeConnect(pkt, sizeof(pkt), clientId, s_cfg.user, s_cfg.pass, KEEPALIVE_S);
  if (!n || s_sock.write(pkt, n) != (int)n) { fail(); return; }
  toState(UP_MQTT);
}

static void stepMqtt() {
  if (s_sock.available() >= 4) {
    uint8_t resp[4];
    s_sock.readBytes(resp, 4);
    uint8_t rc = 0xFF;
    if (mqttParseConnAck(resp, sizeof(resp), rc) && rc == 0) {
      s_lastErr = 0;
      s_failures = 0;
      s_lastPing = millis();
      toState(UP_READY);
      return;
    }
    s_lastErr = rc;          // broker refused: keep the reason for the UI
    fail();
    return;
  }
  if (millis() - s_stateSince > MQTT_TIMEOUT_MS) fail();
}

static void stepReady() {
  if (!s_sock.connected()) { fail(); return; }

  // One line per tick keeps the loop responsive; the ring absorbs bursts.
  if (s_count) {
    const char* line = s_ring[s_head];
    uint8_t pkt[QUEUE_LINE_MAX + 64];
    size_t n = mqttEncodePublish(pkt, sizeof(pkt), s_cfg.topic,
                                 (const uint8_t*)line, std::strlen(line));
    if (n && s_sock.write(pkt, n) == (int)n) {
      s_head = (s_head + 1) % QUEUE_SLOTS;
      s_count--;
      s_sent++;
      s_lastPing = millis();          // any write counts against the keepalive
    } else {
      fail();
    }
    return;
  }

  if (millis() - s_lastPing > KEEPALIVE_S * 1000 / 2) {
    uint8_t pkt[4];
    size_t n = mqttEncodePingReq(pkt, sizeof(pkt));
    if (!n || s_sock.write(pkt, n) != (int)n) { fail(); return; }
    s_lastPing = millis();
  }
  while (s_sock.available()) s_sock.read();   // drain PINGRESP and anything else
}

void loop() {
  if (!s_enabled) return;
  switch (s_state) {
    case UP_WIFI:  stepWifi(); break;
    case UP_TCP:   stepTcp(); break;
    case UP_MQTT:  stepMqtt(); break;
    case UP_READY: stepReady(); break;
    case UP_BACKOFF:
      if ((int32_t)(millis() - s_nextAttempt) >= 0) toState(UP_WIFI);
      break;
    default: break;
  }
}

} // namespace uplink
} // namespace ls
