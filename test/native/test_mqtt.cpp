#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "check.h"
#include "../../src/proto/mqtt.h"

using namespace ls;

void run_mqtt_tests() {
  std::printf("[mqtt]\n");

  uint8_t buf[256];

  // --- Remaining Length varint, at every boundary the spec calls out ---
  {
    uint8_t b[4];
    CHECK(mqttEncodeLength(0, b, sizeof(b)) == 1 && b[0] == 0x00);
    CHECK(mqttEncodeLength(127, b, sizeof(b)) == 1 && b[0] == 0x7F);
    CHECK(mqttEncodeLength(128, b, sizeof(b)) == 2 && b[0] == 0x80 && b[1] == 0x01);
    CHECK(mqttEncodeLength(16383, b, sizeof(b)) == 2 && b[0] == 0xFF && b[1] == 0x7F);
    CHECK(mqttEncodeLength(16384, b, sizeof(b)) == 3 && b[0] == 0x80 && b[1] == 0x80 && b[2] == 0x01);
    CHECK(mqttEncodeLength(268435455u, b, sizeof(b)) == 4);
    CHECK(mqttEncodeLength(268435456u, b, sizeof(b)) == 0);   // past the maximum
    CHECK(mqttEncodeLength(128, b, 1) == 0);                  // would not fit

    // Round-trip.
    for (uint32_t v : {0u, 1u, 127u, 128u, 16383u, 16384u, 2097151u, 2097152u, 268435455u}) {
      size_t n = mqttEncodeLength(v, b, sizeof(b));
      uint32_t back = 0xFFFFFFFF;
      size_t used = 0;
      CHECK(n > 0);
      CHECK(mqttDecodeLength(b, n, back, used));
      CHECK(back == v && used == n);
    }

    // A continuation bit with nothing after it is truncated, not zero.
    uint8_t trunc[1] = {0x80};
    uint32_t v = 0; size_t used = 0;
    CHECK(!mqttDecodeLength(trunc, 1, v, used));
    uint8_t toolong[5] = {0x80, 0x80, 0x80, 0x80, 0x01};
    CHECK(!mqttDecodeLength(toolong, 5, v, used));
  }

  // --- CONNECT, byte for byte, for an anonymous client ---
  {
    size_t n = mqttEncodeConnect(buf, sizeof(buf), "lora-gw", nullptr, nullptr, 60);
    CHECK(n == 21);
    const uint8_t want[] = {
      0x10, 0x13,                                  // CONNECT, remaining 19
      0x00, 0x04, 'M', 'Q', 'T', 'T',              // protocol name
      0x04,                                        // level 4 (3.1.1)
      0x02,                                        // clean session, no auth
      0x00, 0x3C,                                  // keepalive 60 s
      0x00, 0x07, 'l', 'o', 'r', 'a', '-', 'g', 'w'
    };
    CHECK(n == sizeof(want));
    CHECK(std::memcmp(buf, want, sizeof(want)) == 0);
  }

  // --- CONNECT with credentials sets the flag bits and appends both fields ---
  {
    size_t n = mqttEncodeConnect(buf, sizeof(buf), "gw", "user", "pw", 30);
    CHECK(n > 0);
    CHECK(buf[0] == MQTT_CONNECT);
    CHECK(buf[9] == (0x02 | 0x80 | 0x40));         // clean + username + password
    CHECK(buf[10] == 0x00 && buf[11] == 0x1E);     // keepalive 30
    // ...and the payload really carries them.
    CHECK(std::memcmp(buf + n - 2, "pw", 2) == 0);

    // Empty credentials are omitted entirely rather than sent as empty strings.
    size_t m = mqttEncodeConnect(buf, sizeof(buf), "gw", "", "", 30);
    CHECK(m > 0 && buf[9] == 0x02);

    // A password with no username is malformed and refused.
    CHECK(mqttEncodeConnect(buf, sizeof(buf), "gw", nullptr, "pw", 30) == 0);
    CHECK(mqttEncodeConnect(buf, sizeof(buf), "", nullptr, nullptr, 30) == 0);
    CHECK(mqttEncodeConnect(buf, 8, "lora-gw", nullptr, nullptr, 60) == 0);   // no room
  }

  // --- PUBLISH at QoS 0: no packet id, topic then payload ---
  {
    const char* msg = "{\"t\":1}";
    size_t n = mqttEncodePublish(buf, sizeof(buf), "msh/gw", (const uint8_t*)msg, std::strlen(msg));
    const uint8_t want[] = {
      0x30, 0x0F,                                  // PUBLISH QoS0, remaining 15
      0x00, 0x06, 'm', 's', 'h', '/', 'g', 'w',
      '{', '"', 't', '"', ':', '1', '}'
    };
    CHECK(n == sizeof(want));
    CHECK(std::memcmp(buf, want, sizeof(want)) == 0);

    // An empty payload is legal (a bare topic ping); an empty topic is not.
    CHECK(mqttEncodePublish(buf, sizeof(buf), "a", nullptr, 0) == 5);
    CHECK(mqttEncodePublish(buf, sizeof(buf), "", (const uint8_t*)"x", 1) == 0);
    CHECK(mqttEncodePublish(buf, 6, "msh/gw", (const uint8_t*)msg, 7) == 0);   // no room
  }

  // --- a payload past 127 bytes rolls the length varint to two bytes ---
  {
    uint8_t big[200];
    std::memset(big, 'x', sizeof(big));
    uint8_t out[256];
    size_t n = mqttEncodePublish(out, sizeof(out), "t", big, sizeof(big));
    CHECK(n == 1 + 2 + 2 + 1 + 200);
    CHECK(out[1] == 0xCB && out[2] == 0x01);       // remaining = 203 -> 0xCB 0x01
  }

  // --- PINGREQ / DISCONNECT are two fixed bytes ---
  {
    CHECK(mqttEncodePingReq(buf, sizeof(buf)) == 2 && buf[0] == 0xC0 && buf[1] == 0x00);
    CHECK(mqttEncodeDisconnect(buf, sizeof(buf)) == 2 && buf[0] == 0xE0 && buf[1] == 0x00);
    CHECK(mqttEncodePingReq(buf, 1) == 0);
  }

  // --- CONNACK: accepted vs refused, and malformed input fails closed ---
  {
    uint8_t rc = 0xFF;
    const uint8_t ok[] = {0x20, 0x02, 0x00, 0x00};
    CHECK(mqttParseConnAck(ok, sizeof(ok), rc) && rc == 0);

    const uint8_t badCreds[] = {0x20, 0x02, 0x00, 0x04};
    CHECK(mqttParseConnAck(badCreds, sizeof(badCreds), rc) && rc == 4);

    const uint8_t shortPkt[] = {0x20, 0x02, 0x00};
    CHECK(!mqttParseConnAck(shortPkt, sizeof(shortPkt), rc));
    const uint8_t wrongType[] = {0x30, 0x02, 0x00, 0x00};
    CHECK(!mqttParseConnAck(wrongType, sizeof(wrongType), rc));
    const uint8_t wrongLen[] = {0x20, 0x03, 0x00, 0x00};
    CHECK(!mqttParseConnAck(wrongLen, sizeof(wrongLen), rc));
  }
}
