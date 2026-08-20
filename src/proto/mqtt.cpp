#include "mqtt.h"
#include <cstring>

namespace ls {

size_t mqttEncodeLength(uint32_t value, uint8_t* out, size_t cap) {
  if (!out) return 0;
  if (value > 268435455u) return 0;          // the 4-byte maximum
  size_t w = 0;
  do {
    if (w >= cap || w >= 4) return 0;
    uint8_t b = (uint8_t)(value % 128);
    value /= 128;
    if (value) b |= 0x80;
    out[w++] = b;
  } while (value);
  return w;
}

bool mqttDecodeLength(const uint8_t* in, size_t n, uint32_t& value, size_t& used) {
  if (!in) return false;
  uint32_t mult = 1, v = 0;
  size_t i = 0;
  for (; i < n && i < 4; i++) {
    v += (uint32_t)(in[i] & 0x7f) * mult;
    if (!(in[i] & 0x80)) { value = v; used = i + 1; return true; }
    mult *= 128;
  }
  return false;                              // truncated, or more than 4 bytes
}

// Length-prefixed UTF-8 string: 2-byte big-endian length, then the bytes.
static size_t putStr(uint8_t* out, size_t cap, size_t at, const char* s, size_t len) {
  if (at + 2 + len > cap) return 0;
  out[at] = (uint8_t)(len >> 8);
  out[at + 1] = (uint8_t)(len & 0xff);
  if (len) std::memcpy(out + at + 2, s, len);
  return 2 + len;
}

size_t mqttEncodeConnect(uint8_t* out, size_t cap, const char* clientId,
                         const char* user, const char* pass, uint16_t keepaliveSec) {
  if (!out || !clientId) return 0;
  size_t idLen = std::strlen(clientId);
  if (idLen == 0 || idLen > 0xFFFF) return 0;
  size_t userLen = (user && user[0]) ? std::strlen(user) : 0;
  size_t passLen = (pass && pass[0]) ? std::strlen(pass) : 0;
  if (passLen && !userLen) return 0;          // a password without a username is malformed

  // Variable header: "MQTT", level 4, flags, keepalive.
  uint8_t flags = 0x02;                       // clean session
  if (userLen) flags |= 0x80;
  if (passLen) flags |= 0x40;

  size_t varLen = 2 + 4 + 1 + 1 + 2;          // protocol name + level + flags + keepalive
  size_t payLen = 2 + idLen + (userLen ? 2 + userLen : 0) + (passLen ? 2 + passLen : 0);
  uint32_t remaining = (uint32_t)(varLen + payLen);

  uint8_t lenBuf[4];
  size_t lenN = mqttEncodeLength(remaining, lenBuf, sizeof(lenBuf));
  if (!lenN) return 0;
  size_t total = 1 + lenN + remaining;
  if (total > cap) return 0;

  size_t o = 0;
  out[o++] = MQTT_CONNECT;
  std::memcpy(out + o, lenBuf, lenN); o += lenN;

  size_t w = putStr(out, cap, o, "MQTT", 4);
  if (!w) return 0;
  o += w;
  out[o++] = 4;                               // protocol level 4 = 3.1.1
  out[o++] = flags;
  out[o++] = (uint8_t)(keepaliveSec >> 8);
  out[o++] = (uint8_t)(keepaliveSec & 0xff);

  w = putStr(out, cap, o, clientId, idLen);
  if (!w) return 0;
  o += w;
  if (userLen) {
    w = putStr(out, cap, o, user, userLen);
    if (!w) return 0;
    o += w;
  }
  if (passLen) {
    w = putStr(out, cap, o, pass, passLen);
    if (!w) return 0;
    o += w;
  }
  return o;
}

size_t mqttEncodePublish(uint8_t* out, size_t cap, const char* topic,
                         const uint8_t* payload, size_t payloadLen) {
  if (!out || !topic) return 0;
  size_t topicLen = std::strlen(topic);
  if (topicLen == 0 || topicLen > 0xFFFF) return 0;
  if (payloadLen && !payload) return 0;

  uint32_t remaining = (uint32_t)(2 + topicLen + payloadLen);
  uint8_t lenBuf[4];
  size_t lenN = mqttEncodeLength(remaining, lenBuf, sizeof(lenBuf));
  if (!lenN) return 0;
  size_t total = 1 + lenN + remaining;
  if (total > cap) return 0;

  size_t o = 0;
  out[o++] = MQTT_PUBLISH;                    // QoS 0, no retain, no dup
  std::memcpy(out + o, lenBuf, lenN); o += lenN;
  size_t w = putStr(out, cap, o, topic, topicLen);
  if (!w) return 0;
  o += w;
  if (payloadLen) { std::memcpy(out + o, payload, payloadLen); o += payloadLen; }
  return o;
}

size_t mqttEncodePingReq(uint8_t* out, size_t cap) {
  if (!out || cap < 2) return 0;
  out[0] = MQTT_PINGREQ;
  out[1] = 0;
  return 2;
}

size_t mqttEncodeDisconnect(uint8_t* out, size_t cap) {
  if (!out || cap < 2) return 0;
  out[0] = MQTT_DISCONNECT;
  out[1] = 0;
  return 2;
}

bool mqttParseConnAck(const uint8_t* buf, size_t n, uint8_t& returnCode) {
  if (!buf || n < 4) return false;
  if ((buf[0] & 0xF0) != MQTT_CONNACK) return false;
  if (buf[1] != 2) return false;              // CONNACK always has 2 remaining bytes
  returnCode = buf[3];
  return true;
}

} // namespace ls
