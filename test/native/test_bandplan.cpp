#include <cstdio>
#include <cstring>
#include "check.h"
#include "../../src/proto/bandplan.h"

using namespace ls;

void run_bandplan_tests() {
  std::printf("[bandplan]\n");

  // --- the table maps frequencies to the right allocation ---
  {
    CHECK(subBandIndexFor(868000000) >= 0);
    CHECK(std::strcmp(subBandAt((size_t)subBandIndexFor(868100000)).name, "EU g1") == 0);
    CHECK(std::strcmp(subBandAt((size_t)subBandIndexFor(869525000)).name, "EU g3") == 0);
    CHECK(std::strcmp(subBandAt((size_t)subBandIndexFor(868900000)).name, "EU g2") == 0);
    CHECK(std::strcmp(subBandAt((size_t)subBandIndexFor(869800000)).name, "EU g4") == 0);
    CHECK(std::strcmp(subBandAt((size_t)subBandIndexFor(915000000)).name, "900 ISM") == 0);

    // Gaps between allocations are not silently absorbed into a neighbour.
    CHECK(subBandIndexFor(868650000) < 0);      // between g1 and g2
    CHECK(subBandIndexFor(869300000) < 0);      // between g2 and g3
    CHECK(subBandIndexFor(500000000) < 0);

    // Ends are exclusive, starts inclusive.
    CHECK(subBandIndexFor(869400000) == subBandIndexFor(869525000));
    CHECK(subBandIndexFor(869650000) != subBandIndexFor(869525000));

    // The table stays ordered and non-overlapping — the lookup depends on it.
    for (size_t i = 0; i + 1 < SUBBAND_COUNT; i++) {
      CHECK(subBandAt(i).startHz < subBandAt(i).endHz);
      CHECK(subBandAt(i).endHz <= subBandAt(i + 1).startHz);
    }
  }

  // --- the limits themselves: this is the whole point of the feature ---
  {
    CHECK_NEAR(dutyLimitFor(868100000), 0.01, 1e-9);    // ordinary 1% allocation
    CHECK_NEAR(dutyLimitFor(869525000), 0.10, 1e-9);    // Meshtastic sits in the 10% band
    CHECK_NEAR(dutyLimitFor(868900000), 0.001, 1e-9);   // 0.1%
    CHECK(maxPowerDbmFor(868100000) == 14);
    CHECK(maxPowerDbmFor(869525000) == 27);             // 500 mW
    // An unknown frequency is metered conservatively rather than given free rein.
    CHECK_NEAR(dutyLimitFor(500000000), 0.01, 1e-9);
    CHECK(maxPowerDbmFor(500000000) == 14);
  }

  // --- budgets differ per band, which is what a global governor got wrong ---
  {
    BandDuty d;
    CHECK(d.budgetMs(868100000) == 36000);      // 1% of an hour
    CHECK(d.budgetMs(869525000) == 360000);     // 10% of an hour — 10x more airtime
    CHECK(d.budgetMs(868900000) == 3600);       // 0.1%
    CHECK(d.budgetMs(500000000) == 36000);      // unknown -> conservative 1%
  }

  // --- bands are accounted independently ---
  // The bug this replaces: talking to a Meshtastic node on 869.525 consumed the
  // budget for our own traffic on 868.1, and vice versa.
  {
    BandDuty d;
    uint32_t now = 1000;
    d.record(869525000, now, 300000);                    // 300 s on the 10% band
    CHECK(d.airtimeMs(869525000, now) == 300000);
    CHECK(d.airtimeMs(868100000, now) == 0);             // ...costs 868.1 nothing
    CHECK(d.canSend(868100000, now, 30000));             // still has its full 36 s
    CHECK(d.canSend(869525000, now, 50000));             // 300+50 <= 360
    CHECK(!d.canSend(869525000, now, 70000));            // 300+70 > 360

    d.record(868100000, now, 36000);                     // exhaust the 1% band
    CHECK(!d.canSend(868100000, now, 1));
    CHECK(d.canSend(869525000, now, 50000));             // the wide band is unaffected
  }

  // --- a frequency outside the table shares one fallback governor ---
  {
    BandDuty d;
    uint32_t now = 5000;
    d.record(500000000, now, 36000);
    CHECK(!d.canSend(500000000, now, 1));
    CHECK(!d.canSend(400000000, now, 1));                // same fallback bucket
    CHECK(d.canSend(868100000, now, 1));                 // real bands untouched
  }

  // --- usedFraction and the wait estimate are per band too ---
  {
    BandDuty d;
    uint32_t now = 10000;
    d.record(869525000, now, 180000);                    // half of the 10% budget
    CHECK_NEAR(d.usedFraction(869525000, now), 0.5, 1e-9);
    CHECK_NEAR(d.usedFraction(868100000, now), 0.0, 1e-9);
    CHECK(d.timeToNextTxMs(869525000, now, 100000) == 0);        // fits now
    CHECK(d.timeToNextTxMs(868100000, now, 40000) == DutyGovernor::NEVER);  // > whole 1% budget
  }
}
