#include "bandplan.h"

namespace ls {

// Ordered low-to-high and non-overlapping, because the lookup is by frequency
// alone. That is the table's one real limitation: the 900 MHz allocations of
// different jurisdictions genuinely overlap (AS923's 920-925 sits inside US
// 902-928) and cannot be told apart without knowing which regulatory domain the
// operator is in. Rather than mislabel one as the other, 902-928 is carried as a
// single duty-unlimited entry — those regimes cap dwell time and mandate hopping
// instead of duty cycle, which this governor does not model. A user-selected
// regulatory domain would resolve it; until then, non-EU power stays the
// operator's responsibility via Console.
//
// VERIFY against local regulations before transmitting. The EU entries follow the
// commonly-cited ERC REC 70-03 allocations.
static const SubBand BANDS[SUBBAND_COUNT] = {
  {"EU 433",   433050000, 434790000, 0.10, 10},   // 10% at 10 dBm
  {"EU 863",   863000000, 865000000, 0.001, 14},  // 0.1%
  {"EU 865",   865000000, 868000000, 0.01, 14},   // 1%
  {"EU g1",    868000000, 868600000, 0.01, 14},   // 1%  — our default channel
  {"EU g2",    868700000, 869200000, 0.001, 14},  // 0.1%
  {"EU g3",    869400000, 869650000, 0.10, 27},   // 10% at 500 mW — Meshtastic lives here
  {"EU g4",    869700000, 870000000, 0.01, 14},   // 1%
  {"900 ISM",  902000000, 928000000, DUTY_UNLIMITED, 30},
};

const SubBand& subBandAt(size_t i) { return BANDS[i < SUBBAND_COUNT ? i : 0]; }

int subBandIndexFor(uint32_t freqHz) {
  for (size_t i = 0; i < SUBBAND_COUNT; i++)
    if (freqHz >= BANDS[i].startHz && freqHz < BANDS[i].endHz) return (int)i;
  return -1;
}

double dutyLimitFor(uint32_t freqHz) {
  int i = subBandIndexFor(freqHz);
  return i < 0 ? 0.01 : BANDS[i].dutyLimit;   // unknown: assume 1% rather than free rein
}

int8_t maxPowerDbmFor(uint32_t freqHz) {
  int i = subBandIndexFor(freqHz);
  return i < 0 ? (int8_t)14 : BANDS[i].maxPowerDbm;
}

} // namespace ls
