#include <cstdio>
#include <cstring>
#include "check.h"
#include "../../src/proto/applist.h"
#include "../../src/proto/bgsched.h"
#include "../../src/proto/configbundle.h"
#include "../../src/proto/nodetable.h"

using namespace ls;

static void appIndexTests() {
  AppIndex ix;
  ix.add("CR", "Courier");
  ix.add("MCFG", "MeshCfg");
  ix.add("MCHT", "MeshChat");
  ix.add("GW", "Gateway");
  ix.add("BBX", "Blackbox");
  CHECK(ix.count() == 5);
  CHECK(ix.visible() == 5);

  // Filter matches callsign or name, case-insensitively.
  {
    ix.filterClear();
    CHECK(ix.filterPush('m'));
    CHECK(ix.visible() == 2);                       // MCFG, MCHT
    CHECK(ix.filterPush('c'));
    CHECK(ix.visible() == 2);
    CHECK(ix.filterPush('h'));
    CHECK(ix.visible() == 1);                       // MCHT only
    CHECK(ix.at(0) == 2);
    ix.filterPop();
    CHECK(ix.visible() == 2);
    ix.filterClear();
    CHECK(ix.visible() == 5);
    CHECK(!ix.filtering());

    // Name matches too, not just the callsign.
    for (const char* p = "black"; *p; p++) CHECK(ix.filterPush(*p));
    CHECK(ix.visible() == 1 && ix.at(0) == 4);
    ix.filterClear();

    // No match is empty, not everything — a filter that silently matched all
    // would look like it had been ignored.
    CHECK(ix.filterPush('z'));
    CHECK(ix.visible() == 0);
    ix.filterClear();

    // The buffer is bounded and says so.
    for (size_t i = 0; i < AppIndex::FILTER_MAX; i++) CHECK(ix.filterPush('a'));
    CHECK(!ix.filterPush('a'));
    ix.filterClear();
  }

  // Favourites sort to the front, keeping declaration order among themselves.
  {
    ix.setFavorite(3, true);      // GW
    ix.setFavorite(1, true);      // MCFG
    CHECK(ix.at(0) == 1 && ix.at(1) == 3);
    CHECK(ix.at(2) == 0);         // then the rest, in declaration order
    CHECK(ix.positionOf(3) == 1);
    CHECK(ix.visible() == 5);     // favouriting hides nothing

    ix.toggleFavorite(1);
    CHECK(ix.at(0) == 3);
    CHECK(!ix.favorite(1));
  }

  // Recents is a separate view, ordered by use, and excludes never-opened apps.
  {
    ix.touch(2, 10);
    ix.touch(0, 11);
    ix.touch(4, 12);
    ix.setView(AppIndex::VIEW_RECENT);
    CHECK(ix.visible() == 3);
    CHECK(ix.at(0) == 4 && ix.at(1) == 0 && ix.at(2) == 2);
    CHECK(ix.positionOf(1) == -1);              // never opened: not in this view

    // A filter still applies inside the recents view. ('c' would match all three
    // — Blackbox has one too — so use something that actually narrows.)
    CHECK(ix.filterPush('m'));
    CHECK(ix.filterPush('e'));
    CHECK(ix.visible() == 1);                   // MeshChat only
    CHECK(ix.at(0) == 2);
    ix.filterClear();
    ix.setView(AppIndex::VIEW_ALL);
  }

  // Favourites persist by callsign, so reordering main.cpp cannot re-point them.
  {
    uint8_t buf[128];
    size_t n = ix.serializeFavorites(buf, sizeof(buf));
    CHECK(n > 0);

    AppIndex other;                              // deliberately a different order
    other.add("BBX", "Blackbox");
    other.add("GW", "Gateway");
    other.add("CR", "Courier");
    CHECK(other.deserializeFavorites(buf, n));
    CHECK(other.favorite(1));                    // GW, wherever it now sits
    CHECK(!other.favorite(0) && !other.favorite(2));
    CHECK(other.at(0) == 1);

    // Malformed blobs are refused whole and change nothing.
    AppIndex third;
    third.add("GW", "Gateway");
    third.setFavorite(0, true);
    CHECK(!third.deserializeFavorites(buf, 2));
    uint8_t bad[8] = {0xFA, 1, 3, 2, 'G', 'W', 0, 0};   // claims 3 entries, has 1
    CHECK(!third.deserializeFavorites(bad, sizeof(bad)));
    CHECK(third.favorite(0));                    // untouched by the rejected load
  }
}

static void bgScheduleTests() {
  BgSchedule s;
  CHECK(s.active() == 0);

  // Period 0 is "never" — the default, so an app that does no background work
  // costs one comparison per loop instead of a virtual call.
  CHECK(!s.due(0, 1000));
  CHECK(!s.due(0, 999999));

  s.setPeriod(1, 100);
  s.setPeriod(2, 1000);
  CHECK(s.active() == 2);

  CHECK(s.due(1, 5000));            // first call always runs
  CHECK(!s.due(1, 5050));           // too soon
  CHECK(s.due(1, 5100));            // exactly at the period
  CHECK(!s.due(1, 5199));
  CHECK(s.due(1, 5200));

  // Independent per app.
  CHECK(s.due(2, 5200));
  CHECK(!s.due(2, 6000));
  CHECK(s.due(2, 6200));

  // Rollover: unsigned difference, so the 49-day millis() wrap costs nothing.
  {
    BgSchedule w;
    w.setPeriod(0, 1000);
    uint32_t before = 0xFFFFFF00u;
    CHECK(w.due(0, before));
    CHECK(!w.due(0, before + 500));
    CHECK(w.due(0, before + 1000));      // wraps past 2^32 mid-interval
    CHECK(!w.due(0, before + 1200));
  }

  // Out-of-range indices are inert rather than corrupting memory.
  s.setPeriod(BgSchedule::CAP + 5, 10);
  CHECK(!s.due(BgSchedule::CAP + 5, 1));
}

static void configBundleTests() {
  ConfigBundle b;
  const char* psk = "squad-key";
  uint8_t radio[16];
  for (int i = 0; i < 16; i++) radio[i] = (uint8_t)(i * 3);

  CHECK(b.add(CFG_PSK, psk, (uint16_t)std::strlen(psk)));
  CHECK(b.add(CFG_RADIO, radio, sizeof(radio)));
  CHECK(b.add(CFG_IDENT, "alpha", 5));
  CHECK(b.sections() == 3);
  CHECK(!b.add(CFG_PSK, psk, 4));            // duplicate tag refused
  CHECK(!b.add(0, psk, 4));                  // tag 0 reserved

  uint8_t out[512];
  size_t n = b.serialize(out, sizeof(out));
  CHECK(n > 0);
  CHECK(b.serialize(out, 4) == 0);           // no room: writes nothing

  ConfigBundle in;
  CHECK(in.deserialize(out, n));
  CHECK(in.sections() == 3);
  uint16_t len = 0;
  const uint8_t* got = in.find(CFG_RADIO, len);
  CHECK(got && len == 16 && std::memcmp(got, radio, 16) == 0);
  got = in.find(CFG_PSK, len);
  CHECK(got && len == 9 && std::memcmp(got, "squad-key", 9) == 0);
  CHECK(in.find(CFG_ROSTER, len) == nullptr && len == 0);   // absent section

  // A corrupt bundle is rejected as a unit: a half-applied config is worse than
  // none, because the operator cannot tell which half took.
  {
    uint8_t bad[512];
    std::memcpy(bad, out, n);
    bad[10] ^= 0xFF;
    ConfigBundle c;
    CHECK(!c.deserialize(bad, n));
    CHECK(c.sections() == 0);

    CHECK(!c.deserialize(out, n - 1));       // truncated
    CHECK(!c.deserialize(out, 5));
    CHECK(!c.deserialize(nullptr, n));
    uint8_t wrongMagic[16] = {'X', 'C', 1, 0};
    CHECK(!c.deserialize(wrongMagic, sizeof(wrongMagic)));
  }

  // An empty bundle still round-trips (nothing to copy is a valid answer).
  {
    ConfigBundle e, back;
    size_t m = e.serialize(out, sizeof(out));
    CHECK(m == 6);
    CHECK(back.deserialize(out, m));
    CHECK(back.sections() == 0);
  }
}

static void linkTrendTests() {
  // A fading link: RSSI dropping over successive samples yields a negative slope.
  {
    NodeTable t;
    uint32_t now = 100000;
    int16_t rssi = -60;
    for (int i = 0; i < 6; i++) {
      t.heard(0x1234, rssi, 8, now);
      rssi -= 5;
      now += NodeTable::TREND_GAP_MS;
    }
    float slope = t.rssiSlope(0x1234);
    CHECK(slope < -4.0f && slope > -6.0f);
  }

  // A steady link is flat, and an unknown peer is simply zero.
  {
    NodeTable t;
    uint32_t now = 0;
    for (int i = 0; i < 6; i++) { t.heard(0x2222, -80, 5, now); now += NodeTable::TREND_GAP_MS; }
    CHECK(t.rssiSlope(0x2222) == 0.0f);
    CHECK(t.rssiSlope(0x9999) == 0.0f);
  }

  // Fewer than three samples is not a trend.
  {
    NodeTable t;
    t.heard(0x3333, -70, 5, 0);
    t.heard(0x3333, -90, 5, NodeTable::TREND_GAP_MS);
    CHECK(t.rssiSlope(0x3333) == 0.0f);
  }

  // A burst of packets must not swamp the window: samples are rate-limited, so
  // fifty frames in a second still leave the history with one point.
  {
    NodeTable t;
    for (int i = 0; i < 50; i++) t.heard(0x4444, -50 - i, 5, 1000 + i * 10);
    CHECK(t.rssiSlope(0x4444) == 0.0f);
    const Node* n = t.find(0x4444);
    CHECK(n && n->rssiN == 1);
  }
}

static void neighbourDutyTests() {
  NodeTable t;
  uint32_t now = 1000000;

  t.heard(0x0001, -70, 5, now);
  t.setHealth(0x0001, 90, 1, 12, 20, false, 0, now);
  t.heard(0x0002, -80, 4, now);
  t.setHealth(0x0002, 80, 1, 74, 21, false, 0, now);

  CHECK(t.peakNeighbourDuty(now, 60000) == 74);

  // A peer we have not heard from recently says nothing about the cell now.
  t.heard(0x0003, -60, 9, now - 600000);
  t.setHealth(0x0003, 50, 1, 99, 22, false, 0, now - 600000);
  CHECK(t.peakNeighbourDuty(now, 60000) == 74);
  CHECK(t.peakNeighbourDuty(now, 900000) == 99);

  // Peers with no health TLV are not counted as zero-duty; they are unknown.
  NodeTable q;
  q.heard(0x0009, -70, 5, now);
  CHECK(q.peakNeighbourDuty(now, 60000) == 0);
}

void run_scale_tests() {
  std::printf("[scale]\n");
  appIndexTests();
  bgScheduleTests();
  configBundleTests();
  linkTrendTests();
  neighbourDutyTests();
}
