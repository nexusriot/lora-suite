#pragma once
#include <cstdint>
#include <cstddef>

namespace ls {

// Blackbox: a durable record of how the firmware died.
//
// With 39 apps, NimBLE, WiFi, SD, an I2S microphone and an ISR-driven radio in one
// image, a hang or a heap fault currently just reboots and leaves nothing behind.
// This is the ring that survives it: an entry is appended at boot whenever the
// previous run ended abnormally, carrying the reset reason plus a breadcrumb the
// running firmware kept up to date (uptime, foreground app, free heap).
//
// Pure and fixed-capacity so it can be unit-tested and stored as one NVS blob.

// Reset reasons, mirroring esp_reset_reason() so a stored entry means the same
// thing across firmware versions. Only the ones worth distinguishing are named.
enum ResetReason : uint8_t {
  RST_UNKNOWN  = 0,
  RST_POWERON  = 1,
  RST_EXT      = 2,
  RST_SW       = 3,
  RST_PANIC    = 4,   // exception / panic handler
  RST_INT_WDT  = 5,   // interrupt watchdog
  RST_TASK_WDT = 6,   // task watchdog — a wedged main loop
  RST_WDT      = 7,   // other watchdog
  RST_DEEPSLEEP = 8,
  RST_BROWNOUT = 9,
  RST_SDIO     = 10,
};

const char* resetReasonName(uint8_t reason);

// True for the reasons that indicate something went wrong, as opposed to an
// ordinary power-up or a deliberate reset/flash.
bool isAbnormalReset(uint8_t reason);

struct CrashEntry {
  uint16_t bootNum   = 0;   // which boot this crash ended
  uint8_t  reason    = RST_UNKNOWN;
  uint8_t  heapKb    = 0;   // free heap at the last breadcrumb
  uint32_t uptimeSec = 0;   // how long that run survived
  char     app[6]    = {0}; // callsign of the foreground app at the breadcrumb

  // Faulting program counter from the core dump, when one was written. The
  // breadcrumb says which screen was open; this says which instruction — the
  // difference between "it died in MeshChat" and an address to look up in the
  // ELF. Zero when no dump was available (a watchdog reset writes none).
  uint32_t faultPc   = 0;
  char     task[10]  = {0}; // FreeRTOS task that faulted
};

class CrashLog {
public:
  static const size_t CAP = 8;

  void clear() { count_ = 0; head_ = 0; boot_ = 0; }

  // Boot counter: monotonic across reboots, persisted with the log. It is what
  // makes "three crashes in the last four boots" answerable.
  uint16_t bootNum() const { return boot_; }
  void setBootNum(uint16_t n) { boot_ = n; }
  uint16_t nextBoot() { return ++boot_; }

  void add(const CrashEntry& e);
  size_t size() const { return count_; }
  // Newest first — that is the order the viewer wants and the order that makes
  // the recent-crash query simple.
  const CrashEntry& at(size_t i) const;

  // How many of the last `window` boots ended abnormally. Drives safe mode: a node
  // that crashes repeatedly should come up with the risky subsystems disabled
  // rather than crash-looping forever.
  uint8_t recentCrashes(uint16_t window) const;

  size_t serialize(uint8_t* out, size_t cap) const;
  bool   deserialize(const uint8_t* in, size_t n);

private:
  static const uint8_t MAGIC = 0xB1;
  static const uint8_t VERSION = 1;

  CrashEntry ring_[CAP];
  size_t count_ = 0;
  size_t head_ = 0;      // index of the next slot to write
  uint16_t boot_ = 0;
};

// Number of abnormal boots inside the window that trips safe mode.
constexpr uint8_t SAFE_MODE_CRASHES = 3;
constexpr uint16_t SAFE_MODE_WINDOW = 4;

} // namespace ls
