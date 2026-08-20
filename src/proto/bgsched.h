#pragma once
#include <cstdint>
#include <cstddef>

namespace ls {

// Per-app background cadence.
//
// The shell used to call background() on every app every loop. That was free at
// ten apps and is not at forty, of which only a quarter do any work — and it
// stopped being free entirely once light sleep arrived, because each wake now
// pays for a run of empty virtual calls before deciding there is nothing to do.
//
// An app declares how often it wants a tick; everything else is skipped.
// Period 0 means "never" (the default), so an app that does not override
// background() costs one comparison.
class BgSchedule {
public:
  static const size_t CAP = 64;

  void setPeriod(size_t i, uint16_t periodMs) {
    if (i < CAP) period_[i] = periodMs;
  }

  // True when app i is due, and records the tick. Deliberately uses unsigned
  // difference so the 49-day millis() rollover is a non-event rather than a
  // 49-day stall.
  bool due(size_t i, uint32_t now) {
    if (i >= CAP || period_[i] == 0) return false;
    if (!started_[i]) { started_[i] = true; last_[i] = now; return true; }
    if ((uint32_t)(now - last_[i]) < period_[i]) return false;
    last_[i] = now;
    return true;
  }

  uint16_t period(size_t i) const { return i < CAP ? period_[i] : 0; }

  // How many apps want ticks at all — what the saving is measured against.
  size_t active() const {
    size_t n = 0;
    for (size_t i = 0; i < CAP; i++) if (period_[i]) n++;
    return n;
  }

private:
  uint16_t period_[CAP] = {0};
  uint32_t last_[CAP] = {0};
  bool     started_[CAP] = {false};
};

} // namespace ls
