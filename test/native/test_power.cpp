#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "check.h"
#include "../../src/proto/powerpolicy.h"
#include "../../src/proto/crashlog.h"

using namespace ls;

static void powerPolicyTests() {
  // --- battery classification and its boundaries ---
  {
    CHECK(classifyBattery(100) == PWR_PERF);
    CHECK(classifyBattery(60) == PWR_PERF);
    CHECK(classifyBattery(59) == PWR_BALANCED);
    CHECK(classifyBattery(25) == PWR_BALANCED);
    CHECK(classifyBattery(24) == PWR_ENDURANCE);
    CHECK(classifyBattery(10) == PWR_ENDURANCE);
    CHECK(classifyBattery(9) == PWR_SURVIVAL);
    CHECK(classifyBattery(0) == PWR_SURVIVAL);
  }

  // --- the plans actually differ, and only the low states save real power ---
  {
    PowerPlan perf = powerPlanFor(PWR_PERF);
    PowerPlan bal  = powerPlanFor(PWR_BALANCED);
    PowerPlan end  = powerPlanFor(PWR_ENDURANCE);
    PowerPlan surv = powerPlanFor(PWR_SURVIVAL);

    CHECK(perf.cpuMhz == 240 && surv.cpuMhz == 80);
    CHECK(perf.screenOffSec == 0);                  // never blank on mains-ish power
    CHECK(bal.screenOffSec > end.screenOffSec);     // blanks sooner as the cell drops
    CHECK(end.screenOffSec > surv.screenOffSec);

    // The two features that are actual sleep, not dimming, appear together and
    // only in the low states.
    CHECK(!perf.radioDutyCycle && !bal.radioDutyCycle);
    CHECK(end.radioDutyCycle && surv.radioDutyCycle);
    CHECK(!perf.allowLightSleep && !bal.allowLightSleep);
    CHECK(end.allowLightSleep && surv.allowLightSleep);
    CHECK(surv.loopDelayMs > end.loopDelayMs);

    // Brightness is a percentage of the user's setting, never an absolute value —
    // the old behaviour overwrote what was chosen in Settings.
    CHECK(perf.brightnessPct == 100);
    CHECK(surv.brightnessPct < end.brightnessPct);
    for (uint8_t s = 0; s <= PWR_SURVIVAL; s++) CHECK(powerPlanFor(s).brightnessPct <= 100);

    // An out-of-range state must not read past the table.
    CHECK(powerPlanFor(99).cpuMhz == surv.cpuMhz);
  }

  // --- hysteresis: degrade at once, recover only with margin ---
  {
    // 24% classifies as Endurance; from Balanced we degrade immediately.
    CHECK(shouldChangeState(PWR_BALANCED, PWR_ENDURANCE, 24));
    // Recovering to Balanced needs 25 + 5, so at 26 we stay put...
    CHECK(!shouldChangeState(PWR_ENDURANCE, PWR_BALANCED, 26));
    // ...and at 30 we move.
    CHECK(shouldChangeState(PWR_ENDURANCE, PWR_BALANCED, 30));
    // No change requested is never a change.
    CHECK(!shouldChangeState(PWR_PERF, PWR_PERF, 100));

    // A cell hovering at the boundary must not oscillate: repeatedly classifying
    // 25% from Balanced yields Balanced, and from Endurance it will not climb back
    // until 30.
    CHECK(classifyBattery(25) == PWR_BALANCED);
    CHECK(!shouldChangeState(PWR_ENDURANCE, classifyBattery(25), 25));
    CHECK(!shouldChangeState(PWR_ENDURANCE, classifyBattery(29), 29));
    CHECK(shouldChangeState(PWR_ENDURANCE, classifyBattery(30), 30));
  }

  // --- the sleep gate: anything that needs the CPU vetoes ---
  {
    SleepGate g;
    g.policyAllows = true;
    CHECK(mayLightSleep(g));                 // nothing else going on

    for (int which = 0; which < 5; which++) {
      SleepGate v;
      v.policyAllows = true;
      switch (which) {
        case 0: v.bleActive = true; break;
        case 1: v.wifiActive = true; break;
        case 2: v.txPending = true; break;
        case 3: v.userActive = true; break;
        default: v.radioBusy = true; break;
      }
      CHECK(!mayLightSleep(v));              // each veto works on its own
    }

    // Policy is the master switch: in Performance we never sleep even when idle.
    SleepGate off;
    off.policyAllows = false;
    CHECK(!mayLightSleep(off));
    CHECK(!powerPlanFor(PWR_PERF).allowLightSleep);
  }
}

static void crashLogTests() {
  // --- which reasons count as a crash ---
  {
    CHECK(isAbnormalReset(RST_PANIC));
    CHECK(isAbnormalReset(RST_TASK_WDT));
    CHECK(isAbnormalReset(RST_INT_WDT));
    CHECK(isAbnormalReset(RST_BROWNOUT));
    // Flashing the device resets it externally; that is not a crash, and counting
    // it would trip safe mode during ordinary development.
    CHECK(!isAbnormalReset(RST_EXT));
    CHECK(!isAbnormalReset(RST_POWERON));
    CHECK(!isAbnormalReset(RST_SW));
    CHECK(!isAbnormalReset(RST_DEEPSLEEP));
    CHECK(std::strcmp(resetReasonName(RST_TASK_WDT), "task WDT") == 0);
  }

  // --- ring behaviour: newest first, oldest evicted ---
  {
    CrashLog log;
    CHECK(log.size() == 0);
    for (int i = 1; i <= 10; i++) {
      CrashEntry e;
      e.bootNum = (uint16_t)i;
      e.reason = RST_PANIC;
      e.uptimeSec = (uint32_t)(i * 100);
      std::snprintf(e.app, sizeof(e.app), "A%d", i);
      log.add(e);
    }
    CHECK(log.size() == CrashLog::CAP);
    CHECK(log.at(0).bootNum == 10);          // newest first
    CHECK(log.at(1).bootNum == 9);
    CHECK(log.at(CrashLog::CAP - 1).bootNum == 3);   // 1 and 2 evicted
  }

  // --- boot counter and the safe-mode query ---
  {
    CrashLog log;
    log.setBootNum(20);
    CHECK(log.nextBoot() == 21);

    // Three crashes across the last four boots.
    for (uint16_t b : {(uint16_t)18, (uint16_t)19, (uint16_t)21}) {
      CrashEntry e;
      e.bootNum = b;
      e.reason = RST_PANIC;
      log.add(e);
    }
    CHECK(log.recentCrashes(SAFE_MODE_WINDOW) >= SAFE_MODE_CRASHES);

    // A clean reset in the window does not count toward safe mode.
    CrashLog other;
    other.setBootNum(10);
    CrashEntry ok;
    ok.bootNum = 10;
    ok.reason = RST_POWERON;
    other.add(ok);
    CHECK(other.recentCrashes(SAFE_MODE_WINDOW) == 0);

    // Old crashes age out of the window.
    CrashLog aged;
    aged.setBootNum(100);
    CrashEntry old;
    old.bootNum = 10;
    old.reason = RST_PANIC;
    aged.add(old);
    CHECK(aged.recentCrashes(SAFE_MODE_WINDOW) == 0);
  }

  // --- NVS round-trip, and malformed blobs are rejected whole ---
  {
    CrashLog log;
    log.setBootNum(1234);
    for (int i = 1; i <= 3; i++) {
      CrashEntry e;
      e.bootNum = (uint16_t)(1230 + i);
      e.reason = (uint8_t)(i == 2 ? RST_TASK_WDT : RST_PANIC);
      e.heapKb = (uint8_t)(100 + i);
      e.uptimeSec = (uint32_t)(i * 3600);
      std::snprintf(e.app, sizeof(e.app), "MCFG");
      log.add(e);
    }

    uint8_t buf[256];
    size_t n = log.serialize(buf, sizeof(buf));
    CHECK(n > 0);
    CHECK(log.serialize(buf, 3) == 0);            // no room: writes nothing

    CrashLog back;
    CHECK(back.deserialize(buf, n));
    CHECK(back.bootNum() == 1234);
    CHECK(back.size() == 3);
    CHECK(back.at(0).bootNum == 1233);
    CHECK(back.at(0).reason == RST_PANIC);
    CHECK(back.at(1).reason == RST_TASK_WDT);
    CHECK(back.at(2).uptimeSec == 3600);
    CHECK(std::strcmp(back.at(0).app, "MCFG") == 0);

    CrashLog bad;
    CHECK(!bad.deserialize(buf, n - 1));          // truncated
    CHECK(!bad.deserialize(nullptr, n));
    uint8_t wrongMagic[16] = {0};
    CHECK(!bad.deserialize(wrongMagic, sizeof(wrongMagic)));
    uint8_t badCount[8] = {0xB1, 1, 99, 0, 0, 0, 0, 0};
    CHECK(!bad.deserialize(badCount, sizeof(badCount)));
    CHECK(bad.size() == 0);                       // a rejected blob leaves it empty
  }

  // --- an app tag that fills the field stays NUL-terminated ---
  {
    CrashLog log;
    CrashEntry e;
    e.reason = RST_PANIC;
    std::memset(e.app, 'X', sizeof(e.app));       // deliberately unterminated
    log.add(e);
    CHECK(std::strlen(log.at(0).app) == sizeof(e.app) - 1);
  }
}

void run_power_tests() {
  std::printf("[power]\n");
  powerPolicyTests();
  crashLogTests();
}
