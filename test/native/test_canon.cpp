#include <cstdio>
#include <cstring>
#include "check.h"
#include "../../src/proto/frame.h"
#include "../../src/proto/payloads.h"
#include "../../src/crypto/channel.h"

using namespace ls;

// Canon — frozen on-air bytes for every message type.
//
// Every other test in this suite is a round-trip: encode, decode, compare. That
// cannot catch a silent layout change, because the encoder and decoder move
// together — swap two header fields in both and every round-trip still passes
// while every deployed node stops understanding us. These vectors are the fixed
// point that makes such a change fail loudly.
//
// A failure here is NOT necessarily a bug: it means the wire format changed. The
// correct response is to decide whether that was intended, and if so bump
// PROTO_VERSION and regenerate the vectors deliberately (they were produced by a
// generator driving the real encoder). What must never happen is the format
// drifting without anyone noticing.
//
// Frames below share a fixed header: chan 0, hop 3, src 0x1234, dst 0xABCD,
// msgid 7 — so only the type, flags and body vary between vectors.

struct Vector { const char* name; const char* hex; };

static const Vector VECTORS[] = {
  {"TEXT",          "4c03010400033412cdab070002686934be"},
  {"ACK",           "4c03020000033412cdab0700020700de9a"},
  {"BEACON",        "4c03030400033412cdab07000c0000b6153073881adf030c2d2560"},
  {"PING",          "4c03040000033412cdab0700022a000f65"},
  {"PONG",          "4c03050000033412cdab0700052a009cff0a2daf"},
  {"NODEINFO",      "4c03080400033412cdab0700056e31323334e6ed"},
  {"ALERT",         "4c03070400033412cdab070006e048454c50210a12"},
  {"TELEMETRY",     "4c03060400033412cdab07000888ff2300f20358fb016f"},
  {"TIMESYNC",      "4c030a0000033412cdab0700058032746a02fa14"},
  {"WAYPOINT",      "4c030b0400033412cdab070012c05fd1eb90a9205a3a0052414c4c590000000616"},
  {"COUNTDOWN",     "4c030c0400033412cdab070005bc32746a0317d8"},
  {"BEACON_HEALTH", "4c03031400033412cdab070013c0e1e40040787d010a0000004d05c80c150102e4c9"},
  {"TEXT_FRAG_SQZ", "4c03018c00033412cdab070008050103deadbeef016dec"},
  {"TEXT_SEALED",   "4c03014690033412cdab07000e11893326733eb30b966f1c33a6dcdd93"},
};
static const size_t VECTOR_N = sizeof(VECTORS) / sizeof(VECTORS[0]);

static size_t fromHex(const char* h, uint8_t* out, size_t cap) {
  size_t n = std::strlen(h) / 2, w = 0;
  for (size_t i = 0; i < n && w < cap; i++) {
    auto nib = [](char c) -> int {
      if (c >= '0' && c <= '9') return c - '0';
      if (c >= 'a' && c <= 'f') return c - 'a' + 10;
      return -1;
    };
    out[w++] = (uint8_t)((nib(h[i * 2]) << 4) | nib(h[i * 2 + 1]));
  }
  return w;
}

static void base(Frame& f, uint8_t type, uint8_t flags = 0) {
  f = Frame{};
  f.type = type;
  f.flags = flags;
  f.chan = 0;
  f.hop = 3;
  f.src = 0x1234;
  f.dst = 0xABCD;
  f.msgid = 0x0007;
}

// Rebuild each frame exactly as the generator did, so the check is
// encode(frame) == frozen bytes.
static void buildVector(size_t i, Frame& f) {
  switch (i) {
    case 0: base(f, MSG_TEXT, FLAG_MESH); f.setPayload("hi", 2); break;
    case 1: base(f, MSG_ACK); { uint8_t p[2] = {0x07, 0x00}; f.setPayload(p, 2); } break;
    case 2: base(f, MSG_BEACON, FLAG_MESH);
      { Position p; p.lat = 36.4249088; p.lon = 44.5150000; p.altM = 991; p.speedKmh = 12; p.course2 = 45;
        uint8_t b[POSITION_LEN]; packPosition(p, b, sizeof(b)); f.setPayload(b, POSITION_LEN); } break;
    case 3: base(f, MSG_PING); { uint8_t p[2] = {0x2a, 0x00}; f.setPayload(p, 2); } break;
    case 4: base(f, MSG_PONG); { uint8_t p[5] = {0x2a, 0x00, 0x9c, 0xff, 0x0a}; f.setPayload(p, 5); } break;
    case 5: base(f, MSG_NODEINFO, FLAG_MESH); f.setPayload("n1234", 5); break;
    case 6: base(f, MSG_ALERT, FLAG_MESH);
      { uint8_t p[6] = {0xE0, 'H', 'E', 'L', 'P', '!'}; f.setPayload(p, 6); } break;
    case 7: base(f, MSG_TELEMETRY, FLAG_MESH);
      { Telemetry t; t.ax = -120; t.ay = 35; t.az = 1010; t.battPct = 88; t.tempC = -5;
        uint8_t b[TELEMETRY_LEN]; packTelemetry(t, b, sizeof(b)); f.setPayload(b, TELEMETRY_LEN); } break;
    case 8: base(f, MSG_TIMESYNC);
      { TimeSync t; t.unix = 1786000000u; t.source = 2;
        uint8_t b[TIMESYNC_LEN]; packTimeSync(t, b, sizeof(b)); f.setPayload(b, TIMESYNC_LEN); } break;
    case 9: base(f, MSG_WAYPOINT, FLAG_MESH);
      { Waypoint w; w.lat = -33.86; w.lon = 151.209; w.altM = 58; std::strcpy(w.label, "RALLY");
        uint8_t b[WAYPOINT_LEN]; packWaypoint(w, b, sizeof(b)); f.setPayload(b, WAYPOINT_LEN); } break;
    case 10: base(f, MSG_COUNTDOWN, FLAG_MESH);
      { Countdown c; c.unix = 1786000060u; c.code = 3;
        uint8_t b[COUNTDOWN_LEN]; packCountdown(c, b, sizeof(b)); f.setPayload(b, COUNTDOWN_LEN); } break;
    case 11: base(f, MSG_BEACON, FLAG_MESH | FLAG_HEALTH);
      { Position p; p.lat = 1.5; p.lon = 2.5; p.altM = 10;
        uint8_t b[POSITION_LEN + HEALTH_LEN];
        packPosition(p, b, POSITION_LEN);
        Health h; h.battPct = 77; h.uptimeHr = 5; h.heapKb = 200; h.dutyPct = 12; h.tempC = 21;
        h.reboot = 1; h.presence = 2;
        packHealth(h, b + POSITION_LEN, HEALTH_LEN);
        f.setPayload(b, POSITION_LEN + HEALTH_LEN); } break;
    case 12: base(f, MSG_TEXT, FLAG_MESH | FLAG_SQUEEZE | FLAG_FRAGMENT);
      { uint8_t p[8] = {0x05, 0x01, 0x03, 0xde, 0xad, 0xbe, 0xef, 0x01}; f.setPayload(p, 8); } break;
    default: {
      Channel ch;
      ch.setPSK("canon-test-psk");
      base(f, MSG_TEXT, FLAG_MESH);
      f.chan = ch.id();
      f.setPayload("secret", 6);
      ch.seal(f);
      break;
    }
  }
}

void run_canon_tests() {
  std::printf("[canon]\n");

  // The version byte is part of every vector below; changing it invalidates all of
  // them, which is exactly the coupling we want.
  CHECK(PROTO_VERSION == 3);
  CHECK(PROTO_MAGIC == 0x4c);
  CHECK(HEADER_LEN == 13);
  CHECK(CRC_LEN == 2);

  uint8_t want[MAX_FRAME], got[MAX_FRAME];
  for (size_t i = 0; i < VECTOR_N; i++) {
    size_t wn = fromHex(VECTORS[i].hex, want, sizeof(want));

    Frame f;
    buildVector(i, f);
    size_t gn = encode(f, got, sizeof(got));

    bool match = (gn == wn) && std::memcmp(got, want, wn) == 0;
    CHECK(match);
    if (!match) {
      std::printf("    %s: wire format changed\n      want %s\n      got  ",
                  VECTORS[i].name, VECTORS[i].hex);
      for (size_t b = 0; b < gn; b++) std::printf("%02x", got[b]);
      std::printf("\n");
    }

    // Every frozen vector must also still decode, and the magic/version bytes must
    // be where the header says they are.
    Frame back;
    CHECK(decode(want, wn, back));
    CHECK(want[0] == PROTO_MAGIC);
    CHECK(want[1] == PROTO_VERSION);
    CHECK(back.src == 0x1234 && back.dst == 0xABCD && back.msgid == 7 && back.hop == 3);
  }

  // The sealed vector must still open with the same PSK — this is what pins HKDF,
  // ChaCha20 and the truncated HMAC together rather than one layer at a time.
  {
    Channel ch;
    ch.setPSK("canon-test-psk");
    CHECK(ch.id() == 0x90);              // derived channel id is part of the wire image

    size_t wn = fromHex(VECTORS[VECTOR_N - 1].hex, want, sizeof(want));
    Frame f;
    CHECK(decode(want, wn, f));
    CHECK(f.flags & FLAG_ENCRYPTED);
    CHECK(f.flags & FLAG_MAC);
    CHECK(ch.open(f));
    CHECK(f.len == 6);
    CHECK(std::memcmp(f.payload, "secret", 6) == 0);

    // ...and a different PSK must not open it.
    Channel other;
    other.setPSK("wrong-psk");
    Frame g2;
    CHECK(decode(want, wn, g2));
    CHECK(!other.open(g2));
  }

  // A corrupted vector must fail the CRC rather than decode to something plausible.
  {
    size_t wn = fromHex(VECTORS[0].hex, want, sizeof(want));
    want[HEADER_LEN] ^= 0xFF;
    Frame f;
    CHECK(!decode(want, wn, f));
  }
}
