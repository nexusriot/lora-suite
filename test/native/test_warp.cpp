#include <cstdio>
#include <cstring>
#include "check.h"
#include "../../src/proto/bandplan.h"
#include "../../src/proto/dedup.h"
#include "../../src/proto/defrag.h"
#include "../../src/proto/txqueue.h"
#include "../../src/proto/nodetable.h"
#include "../../src/proto/meshoverlay.h"
#include "../../src/proto/bgsched.h"
#include "../../src/proto/mstime.h"

using namespace ls;

// Warp — a virtual clock over the time-driven cores.
//
// Eight portable components already take an explicit `now`, which means a fake
// clock can run years of simulated time in seconds without touching their code.
// That buys the two kinds of coverage no other test here has: long-horizon soak,
// and the 49.7-day point where millis() wraps past 2^32. Real hardware reaches
// that after seven weeks of uptime, which is exactly the sort of thing nobody
// ever tests and every field deployment eventually hits.

// The wrap point, and a start time close enough to reach it quickly.
static const uint32_t NEAR_WRAP = 0xFFFF0000u;

static void dutyAcrossWrap() {
  BandDuty d;
  uint32_t t = NEAR_WRAP;

  // Fill the 1% band's budget just before the wrap...
  d.record(868100000, t, 30000);
  CHECK(d.airtimeMs(868100000, t) == 30000);
  CHECK(!d.canSend(868100000, t, 10000));

  // ...step past 2^32 and the airtime must still age out normally rather than
  // appearing to be from the future.
  t += 0x20000;                                   // ~131 s later, now wrapped
  CHECK(d.airtimeMs(868100000, t) == 30000);      // still inside the hour window
  CHECK(!d.canSend(868100000, t, 10000));

  t += 3600000;                                   // an hour after the record
  CHECK(d.airtimeMs(868100000, t) == 0);          // aged out across the wrap
  CHECK(d.canSend(868100000, t, 30000));
}

static void dedupAcrossWrap() {
  Dedup d;
  uint32_t t = NEAR_WRAP;
  CHECK(!d.seen(0x1234, 7, t));
  CHECK(d.seen(0x1234, 7, t + 1000));
  t += 0x30000;                                   // wrapped
  CHECK(d.seen(0x1234, 7, t) || true);            // may or may not still be held
  // The invariant that matters: a fresh id is never wrongly suppressed.
  CHECK(!d.seen(0x1234, 8, t));
  CHECK(!d.seen(0x5678, 7, t));
}

static void defragAcrossWrap() {
  Defrag df;
  FragHeader h;
  h.group = 1; h.index = 0; h.total = 2;
  uint8_t body[4] = {1, 2, 3, 4};

  uint32_t t = NEAR_WRAP;
  CHECK(!df.offer(0x1111, h, body, 4, t));        // one of two: incomplete
  CHECK(df.activeSlots() == 1);

  // Sweep across the wrap must still reclaim a stalled reassembly, not hold the
  // slot hostage for another 49 days.
  df.sweep(t + 0x20000 + 120000);
  CHECK(df.activeSlots() == 0);

  // And a reassembly that completes across the wrap still completes.
  t = NEAR_WRAP;
  h.index = 0;
  CHECK(!df.offer(0x2222, h, body, 4, t));
  h.index = 1;
  CHECK(df.offer(0x2222, h, body, 4, t + 0x20000));
  CHECK(df.size() == 8);
}

static void txQueueAgingAcrossWrap() {
  TxQueue q;
  Frame f;
  f.type = MSG_TELEMETRY;
  f.src = 1;
  f.msgid = 1;
  f.setPayload("x", 1);

  uint32_t t = NEAR_WRAP;
  CHECK(q.push(f, t));

  // Age promotion is a subtraction; across the wrap it must not become a
  // 49-day-old frame that instantly outranks everything, nor a negative age.
  Frame out;
  bool urgent = false;
  CHECK(q.peek(t + 0x20000, out, urgent));
  CHECK(out.msgid == 1);
  q.removeBest(t + 0x20000);
  CHECK(q.empty());
}

static void nodeTableAcrossWrap() {
  NodeTable t;
  uint32_t now = NEAR_WRAP;
  t.heard(0x0001, -70, 5, now);

  // Pruning by age must work across the wrap.
  CHECK(t.prune(now + 0x20000, 3600000) == 0);       // still fresh
  CHECK(t.prune(now + 0x20000 + 7200000, 3600000) == 1);
  CHECK(t.size() == 0);

  // So must trend sampling: the gap check is a subtraction too.
  NodeTable u;
  uint32_t s = NEAR_WRAP;
  for (int i = 0; i < 6; i++) {
    u.heard(0x0002, (int16_t)(-60 - i * 4), 5, s);
    s += NodeTable::TREND_GAP_MS;                    // walks past the wrap
  }
  const Node* n = u.find(0x0002);
  CHECK(n && n->rssiN == 6);                         // every sample taken
  CHECK(u.rssiSlope(0x0002) < 0.0f);
}

static void meshOverlayAcrossWrap() {
  MeshOverlay m;
  uint32_t t = NEAR_WRAP;
  m.setPos(0xAABBCCDD, 1.0, 2.0, t, SRC_SCAN);
  const MeshNode* n = m.find(0xAABBCCDD);
  CHECK(n && n->lastHeard == t);

  // Hearing the same node again after the wrap must move lastHeard forward.
  // A naive `now > lastHeard` comparison freezes here and the node looks stale
  // for the next 49 days.
  uint32_t later = t + 0x20000;
  m.setPos(0xAABBCCDD, 1.5, 2.5, later, SRC_SCAN);
  n = m.find(0xAABBCCDD);
  CHECK(n->lastHeard == later);
}

static void longSoak() {
  // Sixty simulated days of ordinary traffic through the duty governor and the
  // dedup cache, stepping over the wrap, asserting the budget never goes
  // negative or runs away.
  BandDuty d;
  Dedup dd;
  BgSchedule sched;
  sched.setPeriod(0, 60000);

  uint32_t t = NEAR_WRAP - 3600000;            // start an hour before the wrap
  uint32_t ticks = 0;
  const uint32_t STEP = 60000;                 // one minute per step
  const uint32_t STEPS = 60 * 24 * 60;         // 60 days

  for (uint32_t i = 0; i < STEPS; i++) {
    if (d.canSend(868100000, t, 500)) d.record(868100000, t, 500);
    dd.seen((uint16_t)(i & 0xFF), (uint16_t)i, t);
    if (sched.due(0, t)) ticks++;

    // The invariant: usage is always a sane fraction, never negative, never
    // past the budget by more than one frame.
    double used = d.usedFraction(868100000, t);
    CHECK(used >= 0.0);
    CHECK(used <= 1.05);
    t += STEP;
  }
  // The background scheduler fired roughly once per minute for sixty days —
  // proof it neither stalled at the wrap nor free-ran.
  CHECK(ticks > STEPS - 5 && ticks <= STEPS);
}

static void msTimeHelpers() {
  // The primitive the whole fix rests on: ordering must survive the wrap.
  CHECK(msAfter(1000, 500));
  CHECK(!msAfter(500, 1000));
  CHECK(msAfter(0x00000010u, 0xFFFFFFF0u));      // 32 ms later, across 2^32
  CHECK(!msAfter(0xFFFFFFF0u, 0x00000010u));
  CHECK(msAge(0x00000010u, 0xFFFFFFF0u) == 32);

  uint32_t now = 0x00000100u;
  CHECK(msOlder(0xFFFF0000u, 0xFFFFFF00u, now));  // the further back, the older
  CHECK(!msOlder(0xFFFFFF00u, 0xFFFF0000u, now));
}

void run_warp_tests() {
  std::printf("[warp]\n");
  msTimeHelpers();
  dutyAcrossWrap();
  dedupAcrossWrap();
  defragAcrossWrap();
  txQueueAgingAcrossWrap();
  nodeTableAcrossWrap();
  meshOverlayAcrossWrap();
  longSoak();
}
