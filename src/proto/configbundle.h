#pragma once
#include <cstdint>
#include <cstddef>

namespace ls {

// A portable container for a node's whole configuration, so a second device can
// be commissioned from the first instead of retyping a channel name, a PSK, a
// roster, a rule set and an IR table by hand.
//
// Sections are tagged and length-prefixed, so a bundle written by an older build
// still imports: unknown tags are skipped, missing ones leave that setting alone.
// The whole blob is CRC-checked and rejected as a unit — a half-applied config is
// worse than none, because the operator would have no idea which half took.
enum CfgSection : uint8_t {
  CFG_MESHCFG = 1,   // MeshtasticCfg blob
  CFG_RADIO   = 2,   // RadioCfg blob
  CFG_PSK     = 3,   // channel pre-shared key (text)
  CFG_ROSTER  = 4,   // serialized Roster
  CFG_RULES   = 5,   // serialized RuleEngine
  CFG_IRCODES = 6,   // serialized IrCodeSet
  CFG_IDENT   = 7,   // callsign only — the address is NOT copied (see below)
};

class ConfigBundle {
public:
  static const size_t CAP = 4096;
  static const size_t MAX_SECTIONS = 12;

  void clear() { used_ = 0; n_ = 0; }

  bool add(uint8_t tag, const void* data, uint16_t len);
  const uint8_t* find(uint8_t tag, uint16_t& len) const;
  size_t sections() const { return n_; }
  uint8_t tagAt(size_t i) const { return i < n_ ? tag_[i] : 0; }

  size_t serialize(uint8_t* out, size_t cap) const;
  bool   deserialize(const uint8_t* in, size_t n);

private:
  static const uint8_t MAGIC0 = 'L';
  static const uint8_t MAGIC1 = 'C';
  static const uint8_t VERSION = 1;

  uint8_t  buf_[CAP] = {0};
  size_t   used_ = 0;
  uint8_t  tag_[MAX_SECTIONS] = {0};
  uint16_t off_[MAX_SECTIONS] = {0};
  uint16_t len_[MAX_SECTIONS] = {0};
  size_t   n_ = 0;
};

} // namespace ls
