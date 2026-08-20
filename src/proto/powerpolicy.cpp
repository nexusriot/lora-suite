#include "powerpolicy.h"

namespace ls {

PowerPlan powerPlanFor(uint8_t state) {
  switch (state) {
    case PWR_PERF:
      return {240, 100, 0,   false, false, 10};
    case PWR_BALANCED:
      return {160, 80,  120, false, false, 10};
    case PWR_ENDURANCE:
      // The first state that genuinely saves power rather than dimming: the screen
      // blanks quickly and the radio starts duty-cycling its receiver.
      return {80,  50,  30,  true,  true,  20};
    default:
      // Survival: the display is off almost immediately and the radio listens in
      // short windows. The node stays reachable, but barely draws.
      return {80,  30,  10,  true,  true,  40};
  }
}

const char* powerStateName(uint8_t state) {
  switch (state) {
    case PWR_PERF:      return "Performance";
    case PWR_BALANCED:  return "Balanced";
    case PWR_ENDURANCE: return "Endurance";
    default:            return "SURVIVAL";
  }
}

uint8_t classifyBattery(int battPct) {
  if (battPct < 10) return PWR_SURVIVAL;
  if (battPct < 25) return PWR_ENDURANCE;
  if (battPct < 60) return PWR_BALANCED;
  return PWR_PERF;
}

uint8_t upThreshold(uint8_t state) {
  switch (state) {
    case PWR_PERF:      return 60;
    case PWR_BALANCED:  return 25;
    case PWR_ENDURANCE: return 10;
    default:            return 0;
  }
}

bool shouldChangeState(uint8_t cur, uint8_t target, int battPct) {
  if (target == cur) return false;
  if (target > cur) return true;                       // degrade at once
  return battPct >= (int)upThreshold(target) + RECOVER_MARGIN;   // recover with margin
}

bool mayLightSleep(const SleepGate& g) {
  if (!g.policyAllows) return false;
  // Any of these means something else needs the CPU or a live link that a sleep
  // would disturb. All are cheap to check and all have bitten embedded designs
  // that slept optimistically.
  if (g.bleActive || g.wifiActive) return false;
  if (g.txPending || g.radioBusy) return false;
  if (g.userActive) return false;
  return true;
}

} // namespace ls
