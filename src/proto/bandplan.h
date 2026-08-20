#pragma once
#include <cstdint>
#include <cstddef>
#include "duty.h"

namespace ls {

// Regulatory sub-bands, and duty-cycle accounting done per sub-band rather than
// globally.
//
// This matters because the limits are not uniform: in EU 863-870 the ordinary
// 868.0-868.6 allocation is 1% at 14 dBm, while 869.4-869.65 is **10% at 27 dBm**
// — and the Meshtastic channel (869.525) sits in the latter. Metering everything
// against one 1% budget both under-uses the wide band by 10x and would over-use a
// 0.1% band by 10x. The budget is per sub-band in the regulations, so it is per
// sub-band here.
//
// VERIFY the table against local regulations before transmitting; these are the
// commonly-cited EU ERC REC 70-03 / EN 300 220 allocations. Regions without a
// duty-cycle regime (US 902-928 uses dwell time and frequency hopping instead)
// are represented as unlimited entries — see UNLIMITED below.

struct SubBand {
  const char* name;
  uint32_t    startHz;
  uint32_t    endHz;       // exclusive
  double      dutyLimit;   // fraction of the window, e.g. 0.01 = 1%
  int8_t      maxPowerDbm; // e.r.p. ceiling for the band
};

// A duty limit of 1.0 means "no duty restriction in this regime" — the governor
// still tracks airtime (useful for the Ledger) but never refuses.
constexpr double DUTY_UNLIMITED = 1.0;

enum { SUBBAND_COUNT = 8 };

const SubBand& subBandAt(size_t i);

// Index of the sub-band containing freqHz, or -1 when the frequency falls outside
// every known allocation. An unknown frequency is treated conservatively by the
// governor (see BandDuty) rather than being given free rein.
int subBandIndexFor(uint32_t freqHz);

// Convenience: the limits that apply at a frequency. Returns the conservative
// fallback (1%, 14 dBm) when the frequency is outside the table.
double dutyLimitFor(uint32_t freqHz);
int8_t maxPowerDbmFor(uint32_t freqHz);

// Duty accounting split across sub-bands. Each band keeps its own rolling-window
// governor, so airtime spent talking to a Meshtastic node on 869.525 never eats
// the budget for our own traffic on 868.x, and vice versa.
//
// Frequencies outside the table share one conservative fallback governor at 1%,
// so an unrecognised band cannot be used to escape accounting entirely.
class BandDuty {
public:
  BandDuty() { applyLimits(); }

  void setWindow(uint32_t windowMs) {
    for (size_t i = 0; i <= SUBBAND_COUNT; i++) bands_[i].setWindow(windowMs);
  }

  bool canSend(uint32_t freqHz, uint32_t now, uint32_t toaMs) const {
    return governor(freqHz).canSend(now, toaMs);
  }
  uint32_t timeToNextTxMs(uint32_t freqHz, uint32_t now, uint32_t toaMs) const {
    return governor(freqHz).timeToNextTxMs(now, toaMs);
  }
  void record(uint32_t freqHz, uint32_t now, uint32_t toaMs) {
    governor(freqHz).record(now, toaMs);
  }
  double usedFraction(uint32_t freqHz, uint32_t now) const {
    return governor(freqHz).usedFraction(now);
  }
  uint32_t budgetMs(uint32_t freqHz) const { return governor(freqHz).budgetMs(); }
  uint32_t airtimeMs(uint32_t freqHz, uint32_t now) const { return governor(freqHz).airtimeMs(now); }

  // Per-band access for the Ledger view. Index SUBBAND_COUNT is the out-of-table
  // fallback.
  const DutyGovernor& governorAt(size_t i) const { return bands_[i <= (size_t)SUBBAND_COUNT ? i : (size_t)SUBBAND_COUNT]; }

private:
  DutyGovernor bands_[SUBBAND_COUNT + 1];   // +1 = the out-of-table fallback

  void applyLimits() {
    for (size_t i = 0; i < SUBBAND_COUNT; i++) bands_[i].setLimit(subBandAt(i).dutyLimit);
    bands_[SUBBAND_COUNT].setLimit(0.01);   // unknown band: assume the strict-ish 1%
  }

  DutyGovernor& governor(uint32_t freqHz) {
    int i = subBandIndexFor(freqHz);
    return bands_[i < 0 ? (size_t)SUBBAND_COUNT : (size_t)i];
  }
  const DutyGovernor& governor(uint32_t freqHz) const {
    int i = subBandIndexFor(freqHz);
    return bands_[i < 0 ? (size_t)SUBBAND_COUNT : (size_t)i];
  }
};

} // namespace ls
