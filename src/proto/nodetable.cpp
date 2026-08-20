#include "nodetable.h"
#include <cstring>
#include "mstime.h"

namespace ls {

Node* NodeTable::find(uint16_t addr) {
  for (size_t i = 0; i < count_; i++)
    if (nodes_[i].addr == addr) return &nodes_[i];
  return nullptr;
}

const Node* NodeTable::find(uint16_t addr) const {
  for (size_t i = 0; i < count_; i++)
    if (nodes_[i].addr == addr) return &nodes_[i];
  return nullptr;
}

Node& NodeTable::slotFor(uint16_t addr, uint32_t now) {
  if (Node* n = find(addr)) return *n;
  if (count_ < CAP) {
    Node& n = nodes_[count_++];
    n = Node{};
    n.addr = addr;
    return n;
  }
  // full: evict the least-recently-heard slot. Compared by age rather than by
  // raw timestamp, so a millis() rollover cannot make the newest entry look
  // oldest and evict the peer we just heard from.
  size_t oldest = 0;
  for (size_t i = 1; i < count_; i++)
    if (msOlder(nodes_[i].lastHeard, nodes_[oldest].lastHeard, now)) oldest = i;
  nodes_[oldest] = Node{};
  nodes_[oldest].addr = addr;
  return nodes_[oldest];
}

Node& NodeTable::heard(uint16_t addr, int16_t rssi, int8_t snr, uint32_t now) {
  Node& n = slotFor(addr, now);
  n.rssi = rssi;
  n.snr = snr;
  n.lastHeard = now;
  n.packets++;

  // Sample the trend on a slow period. Unsigned difference, so a millis()
  // rollover costs one sample rather than stalling the history for 49 days.
  if (n.rssiN == 0 || (uint32_t)(now - n.lastTrendMs) >= TREND_GAP_MS) {
    int16_t clamped = rssi < -128 ? -128 : (rssi > 127 ? 127 : rssi);
    n.rssiHist[n.rssiHead] = (int8_t)clamped;
    n.rssiHead = (uint8_t)((n.rssiHead + 1) % Node::TREND_CAP);
    if (n.rssiN < Node::TREND_CAP) n.rssiN++;
    n.lastTrendMs = now;
  }
  return n;
}

float NodeTable::rssiSlope(uint16_t addr) const {
  const Node* n = find(addr);
  if (!n || n->rssiN < 3) return 0.0f;

  // Least squares against the sample index: the samples are evenly spaced by
  // construction, so index is a fine stand-in for time and avoids storing one.
  size_t cnt = n->rssiN;
  size_t start = (size_t)(n->rssiHead + Node::TREND_CAP - cnt) % Node::TREND_CAP;
  double sx = 0, sy = 0, sxy = 0, sxx = 0;
  for (size_t i = 0; i < cnt; i++) {
    double x = (double)i;
    double y = (double)n->rssiHist[(start + i) % Node::TREND_CAP];
    sx += x; sy += y; sxy += x * y; sxx += x * x;
  }
  double denom = (double)cnt * sxx - sx * sx;
  if (denom == 0) return 0.0f;
  return (float)(((double)cnt * sxy - sx * sy) / denom);
}

uint8_t NodeTable::peakNeighbourDuty(uint32_t now, uint32_t withinMs) const {
  uint8_t peak = 0;
  for (size_t i = 0; i < count_; i++) {
    const Node& n = nodes_[i];
    if (!n.hasHealth) continue;
    if ((uint32_t)(now - n.lastHeard) > withinMs) continue;   // stale: says nothing about now
    if (n.dutyPct > peak) peak = n.dutyPct;
  }
  return peak;
}

void NodeTable::setPos(uint16_t addr, double lat, double lon, uint32_t now) {
  Node& n = slotFor(addr, now);
  n.hasPos = true;
  n.lat = lat;
  n.lon = lon;
  if (now > n.lastHeard) n.lastHeard = now;
}

void NodeTable::setName(uint16_t addr, const char* name, uint32_t now) {
  Node& n = slotFor(addr, now);
  std::strncpy(n.name, name, sizeof(n.name) - 1);
  n.name[sizeof(n.name) - 1] = 0;
  if (now > n.lastHeard) n.lastHeard = now;
}

void NodeTable::setHealth(uint16_t addr, uint8_t battPct, uint8_t uptimeHr,
                          uint8_t dutyPct, int8_t tempC, bool lowpwr, uint8_t presence, uint32_t now) {
  Node& n = slotFor(addr, now);
  n.hasHealth = true;
  n.battPct = battPct;
  n.uptimeHr = uptimeHr;
  n.dutyPct = dutyPct;
  n.tempC = tempC;
  n.lowpwr = lowpwr;
  n.presence = presence;
  if (now > n.lastHeard) n.lastHeard = now;
}

size_t NodeTable::prune(uint32_t now, uint32_t ttlMs) {
  size_t removed = 0;
  size_t w = 0;
  for (size_t i = 0; i < count_; i++) {
    if (now - nodes_[i].lastHeard <= ttlMs) {
      if (w != i) nodes_[w] = nodes_[i];
      w++;
    } else {
      removed++;
    }
  }
  count_ = w;
  return removed;
}

} // namespace ls
