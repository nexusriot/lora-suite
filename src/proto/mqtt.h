#pragma once
#include <cstdint>
#include <cstddef>

namespace ls {

// Minimal MQTT 3.1.1 packet builder — enough to publish, which is all a gateway
// does. Hand-rolled rather than pulling in a client library for the same reason
// the AES, protobuf and base64 in this tree are: it keeps the wire-facing logic
// portable and host-testable, and the subset needed here is small.
//
// Only what an uplink uses: CONNECT, PUBLISH at QoS 0, PINGREQ, DISCONNECT, and
// enough CONNACK parsing to tell success from a broker refusal. No subscribe, no
// QoS 1/2, no session state.
//
// Every encoder returns the number of bytes written, or 0 if the buffer is too
// small or an argument is invalid — no partial packets.

constexpr uint8_t MQTT_CONNECT    = 0x10;
constexpr uint8_t MQTT_CONNACK    = 0x20;
constexpr uint8_t MQTT_PUBLISH    = 0x30;
constexpr uint8_t MQTT_PINGREQ    = 0xC0;
constexpr uint8_t MQTT_PINGRESP   = 0xD0;
constexpr uint8_t MQTT_DISCONNECT = 0xE0;

// Remaining Length is a 1-4 byte varint, 7 bits per byte, high bit = continue.
// Returns bytes written (1..4), or 0 if the value exceeds the 4-byte maximum.
size_t mqttEncodeLength(uint32_t value, uint8_t* out, size_t cap);

// Decodes one; `used` receives the byte count consumed. False on a malformed or
// truncated varint.
bool mqttDecodeLength(const uint8_t* in, size_t n, uint32_t& value, size_t& used);

// CONNECT with a clean session. user/pass may be null or empty for an open broker
// (the flags and payload fields are then omitted, which is what brokers expect —
// sending empty strings is not the same thing).
size_t mqttEncodeConnect(uint8_t* out, size_t cap, const char* clientId,
                         const char* user, const char* pass, uint16_t keepaliveSec);

// PUBLISH, QoS 0, no retain: no packet id, no acknowledgement to wait for.
size_t mqttEncodePublish(uint8_t* out, size_t cap, const char* topic,
                         const uint8_t* payload, size_t payloadLen);

size_t mqttEncodePingReq(uint8_t* out, size_t cap);
size_t mqttEncodeDisconnect(uint8_t* out, size_t cap);

// True when buf holds a complete CONNACK; `returnCode` is 0 on success and
// otherwise the broker's refusal reason (1 = bad protocol version, 4 = bad
// credentials, 5 = not authorized).
bool mqttParseConnAck(const uint8_t* buf, size_t n, uint8_t& returnCode);

} // namespace ls
