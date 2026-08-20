#pragma once
#include <cstdint>
#include <cstddef>

namespace ls {

// WiFi + MQTT uplink for the Gateway: publishes the same newline-delimited JSON
// the USB console emits, so a Cardputer can feed a broker (and from there a map,
// or a meshobserv fork) with no laptop tethered to it.
//
// Design constraints this has to respect:
//  - The LoRa RX path must never stall waiting on a socket. Lines are dropped into
//    a small ring from the radio callback and published later from the main loop.
//  - Nothing here may block for long. Connection is a state machine driven one
//    step per loop() call, with backoff, rather than a blocking connect.
//  - WiFi and BLE share the 2.4 GHz radio; running both degrades each. The
//    Gateway screen warns, and enabling one does not auto-disable the other.
namespace uplink {

enum State : uint8_t {
  UP_OFF = 0,
  UP_WIFI,        // associating
  UP_TCP,         // opening the broker socket
  UP_MQTT,        // CONNECT sent, waiting for CONNACK
  UP_READY,       // publishing
  UP_BACKOFF,     // failed; waiting before the next attempt
};

struct Config {
  char     host[48] = {0};
  uint16_t port = 1883;
  char     topic[48] = "lora-suite/gw";
  char     user[24] = {0};
  char     pass[32] = {0};
};

void begin(const Config& cfg);   // store settings; does not connect
void enable(bool on);            // start/stop the state machine
bool enabled();
State state();
const char* stateName();

// Queue one line for publication. Safe to call from the RX path: it only copies
// into the ring. Returns false if the ring is full (the line is dropped — the
// radio must not wait on the network).
bool publish(const char* line);

void loop();                     // drive the state machine; call from the main loop

uint32_t sent();
uint32_t dropped();
uint8_t  lastError();            // MQTT CONNACK return code, or 0

} // namespace uplink
} // namespace ls
