#pragma once
#include <cstdint>

namespace ls {

// Battery-driven power states and what each one actually does. The policy lives
// here, separate from the hardware, so the thresholds, hysteresis and the
// conditions under which sleeping is safe can be unit-tested without a board —
// which matters because the failure mode of getting this wrong is a device that
// sleeps through traffic or never wakes up.
enum PowerState : uint8_t {
  PWR_PERF      = 0,
  PWR_BALANCED  = 1,
  PWR_ENDURANCE = 2,
  PWR_SURVIVAL  = 3,
};

struct PowerPlan {
  uint16_t cpuMhz;           // CPU clock
  uint8_t  brightnessPct;    // percentage OF THE USER'S configured brightness, not absolute
  uint16_t screenOffSec;     // blank the display after this long idle; 0 = never
  bool     radioDutyCycle;   // put the SX1262 in hardware RX duty-cycle mode
  bool     allowLightSleep;  // permit CPU light sleep between ticks
  uint16_t loopDelayMs;      // main-loop pacing
};

PowerPlan powerPlanFor(uint8_t state);
const char* powerStateName(uint8_t state);

// Battery percentage -> state.
uint8_t classifyBattery(int battPct);

// The recovery threshold for a state, used with a margin so a cell hovering on a
// boundary does not oscillate between plans.
uint8_t upThreshold(uint8_t state);
constexpr uint8_t RECOVER_MARGIN = 5;

// Should we move from `cur` to `target` given the current level? Degrading is
// immediate (the battery is telling us something now); recovering needs the extra
// margin above the threshold.
bool shouldChangeState(uint8_t cur, uint8_t target, int battPct);

// Everything that can veto a light sleep. Sleeping is only correct when nothing
// else needs the CPU: a radio transmission queued, a BLE or WiFi stack that would
// lose its connection, or a user actively pressing keys.
struct SleepGate {
  bool policyAllows = false;   // from PowerPlan::allowLightSleep
  bool bleActive    = false;
  bool wifiActive   = false;
  bool txPending    = false;   // frames waiting in the Marshal queue
  bool userActive   = false;   // a key within the recent-input window
  bool radioBusy    = false;   // mid-reception / foreign-protocol app owns the radio
};

bool mayLightSleep(const SleepGate& g);

// How long a single light sleep may last. Kept short because the keyboard
// controller's interrupt line is unreliable on this unit, so keys are found by
// polling — the sleep quantum is therefore also the worst-case key latency.
constexpr uint32_t LIGHT_SLEEP_MS = 60;

} // namespace ls
