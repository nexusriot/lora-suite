#include "crashlog.h"
#include <cstring>

namespace ls {

const char* resetReasonName(uint8_t reason) {
  switch (reason) {
    case RST_POWERON:   return "power-on";
    case RST_EXT:       return "ext reset";
    case RST_SW:        return "sw reset";
    case RST_PANIC:     return "PANIC";
    case RST_INT_WDT:   return "int WDT";
    case RST_TASK_WDT:  return "task WDT";
    case RST_WDT:       return "WDT";
    case RST_DEEPSLEEP: return "deep sleep";
    case RST_BROWNOUT:  return "BROWNOUT";
    case RST_SDIO:      return "sdio";
    default:            return "unknown";
  }
}

bool isAbnormalReset(uint8_t reason) {
  switch (reason) {
    case RST_PANIC:
    case RST_INT_WDT:
    case RST_TASK_WDT:
    case RST_WDT:
    case RST_BROWNOUT:
      return true;
    default:
      // Power-on, external reset (the flash tool), a deliberate software reset and
      // deep-sleep wake are all normal ways for a run to end.
      return false;
  }
}

void CrashLog::add(const CrashEntry& e) {
  ring_[head_] = e;
  ring_[head_].app[sizeof(ring_[head_].app) - 1] = 0;   // never store an unterminated tag
  head_ = (head_ + 1) % CAP;
  if (count_ < CAP) count_++;
}

const CrashEntry& CrashLog::at(size_t i) const {
  // Newest first: head_ points one past the newest entry.
  size_t idx = (head_ + CAP - 1 - (i % (count_ ? count_ : 1))) % CAP;
  return ring_[idx];
}

uint8_t CrashLog::recentCrashes(uint16_t window) const {
  uint8_t n = 0;
  for (size_t i = 0; i < count_; i++) {
    const CrashEntry& e = at(i);
    // bootNum is monotonic, so "within the window" is a subtraction. Entries older
    // than the window stop the scan — at() is newest-first and bootNum descends.
    if (boot_ >= e.bootNum && (uint16_t)(boot_ - e.bootNum) < window) {
      if (isAbnormalReset(e.reason)) n++;
    } else {
      break;
    }
  }
  return n;
}

// Blob: magic, version, count, boot number, then `count` entries newest-first.
size_t CrashLog::serialize(uint8_t* out, size_t cap) const {
  size_t need = 5 + count_ * sizeof(CrashEntry);
  if (!out || cap < need) return 0;
  size_t o = 0;
  out[o++] = MAGIC;
  out[o++] = VERSION;
  out[o++] = (uint8_t)count_;
  out[o++] = (uint8_t)(boot_ & 0xFF);
  out[o++] = (uint8_t)(boot_ >> 8);
  for (size_t i = 0; i < count_; i++) {
    CrashEntry e = at(i);
    std::memcpy(out + o, &e, sizeof(e));
    o += sizeof(e);
  }
  return o;
}

bool CrashLog::deserialize(const uint8_t* in, size_t n) {
  if (!in || n < 5) return false;
  if (in[0] != MAGIC || in[1] != VERSION) return false;
  size_t cnt = in[2];
  if (cnt > CAP) return false;
  if (n < 5 + cnt * sizeof(CrashEntry)) return false;   // truncated: reject whole

  clear();
  boot_ = (uint16_t)in[3] | ((uint16_t)in[4] << 8);
  // Stored newest-first; replay oldest-first so the ring ends up in the same order.
  for (size_t i = 0; i < cnt; i++) {
    CrashEntry e;
    std::memcpy(&e, in + 5 + (cnt - 1 - i) * sizeof(CrashEntry), sizeof(e));
    e.app[sizeof(e.app) - 1] = 0;
    add(e);
  }
  return true;
}

} // namespace ls
