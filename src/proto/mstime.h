#pragma once
#include <cstdint>

namespace ls {

// Wrap-safe comparisons for millis() timestamps.
//
// millis() rolls past 2^32 after 49.7 days, and every `a > b` on two timestamps
// is wrong across that boundary — the newer value compares as older, so staleness
// freezes and "evict the oldest" evicts the newest. Ages computed as `now - then`
// were always fine; direct magnitude comparisons were not.
//
// These use signed-difference (serial-number) comparison, which is correct for
// any pair less than 2^31 ms — about 24 days — apart. Beyond that no comparison
// can recover the order, and both entries are stale enough that either answer is
// acceptable.

inline bool msAfter(uint32_t a, uint32_t b) { return (int32_t)(a - b) > 0; }

inline uint32_t msAge(uint32_t now, uint32_t then) { return (uint32_t)(now - then); }

// True when `a` is older than `b`, relative to `now` — the comparison an
// evict-the-least-recently-used loop actually wants.
inline bool msOlder(uint32_t a, uint32_t b, uint32_t now) {
  return msAge(now, a) > msAge(now, b);
}

} // namespace ls
