#pragma once
#include <cstdint>
#include <cstddef>

namespace ls {

// One known peer, populated by any received frame and enriched by BEACON/NODEINFO.
struct Node {
  uint16_t addr      = 0;
  int16_t  rssi      = 0;      // dBm of last packet
  int8_t   snr       = 0;      // dB
  uint32_t lastHeard = 0;      // ms
  uint32_t packets   = 0;
  bool     hasPos    = false;
  double   lat       = 0;
  double   lon       = 0;
  char     name[12]  = {0};    // from NODEINFO
  bool     hasHealth = false;  // from a Pulse TLV
  uint8_t  battPct   = 0;
  uint8_t  uptimeHr  = 0;
  uint8_t  dutyPct   = 0;
  int8_t   tempC     = 0;
  bool     lowpwr    = false;
  uint8_t  presence  = 0;      // Presence state from the peer's health TLV

  // Rolling RSSI history for the link trend. Sampled on a slow period rather
  // than per packet: a burst of frames says nothing about how the link is
  // changing, and would swamp the window in seconds.
  static const size_t TREND_CAP = 8;
  int8_t   rssiHist[TREND_CAP] = {0};
  uint8_t  rssiN = 0;
  uint8_t  rssiHead = 0;
  uint32_t lastTrendMs = 0;
};

// Fixed-capacity table (no heap). Newest-heard wins on overflow.
class NodeTable {
public:
  static const size_t CAP = 32;

  // Record activity from addr. Returns the slot.
  Node& heard(uint16_t addr, int16_t rssi, int8_t snr, uint32_t now);
  void  setPos(uint16_t addr, double lat, double lon, uint32_t now);
  void  setName(uint16_t addr, const char* name, uint32_t now);
  void  setHealth(uint16_t addr, uint8_t battPct, uint8_t uptimeHr,
                  uint8_t dutyPct, int8_t tempC, bool lowpwr, uint8_t presence, uint32_t now);

  Node* find(uint16_t addr);
  const Node* find(uint16_t addr) const;

  // Least-squares RSSI slope for a peer, in dB per sample (negative = fading).
  // Zero with fewer than three samples — a trend needs more than two points to
  // mean anything.
  float rssiSlope(uint16_t addr) const;

  // The highest duty-cycle figure reported by any peer heard recently.
  //
  // Every peer's duty already arrives in the Pulse health TLV and, until now,
  // was only ever displayed. Marshal's CAD answers "is the channel busy this
  // instant"; this answers "is the cell collectively saturated", which is the
  // question that should decide whether non-urgent traffic waits.
  uint8_t peakNeighbourDuty(uint32_t now, uint32_t withinMs) const;
  size_t size() const { return count_; }
  const Node& at(size_t i) const { return nodes_[i]; }

  // Drop nodes not heard within ttlMs. Returns count removed.
  size_t prune(uint32_t now, uint32_t ttlMs);

  // Minimum gap between RSSI trend samples.
  static const uint32_t TREND_GAP_MS = 30000;

private:
  Node nodes_[CAP] = {};
  size_t count_ = 0;
  Node& slotFor(uint16_t addr, uint32_t now);
};

} // namespace ls
