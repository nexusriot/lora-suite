#include "configbundle.h"
#include "frame.h"      // crc16
#include <cstring>

namespace ls {

bool ConfigBundle::add(uint8_t tag, const void* data, uint16_t len) {
  if (n_ >= MAX_SECTIONS || tag == 0) return false;
  if (len && !data) return false;
  if (used_ + len > CAP) return false;
  for (size_t i = 0; i < n_; i++) if (tag_[i] == tag) return false;   // no duplicates
  tag_[n_] = tag;
  off_[n_] = (uint16_t)used_;
  len_[n_] = len;
  if (len) std::memcpy(buf_ + used_, data, len);
  used_ += len;
  n_++;
  return true;
}

const uint8_t* ConfigBundle::find(uint8_t tag, uint16_t& len) const {
  for (size_t i = 0; i < n_; i++)
    if (tag_[i] == tag) { len = len_[i]; return buf_ + off_[i]; }
  len = 0;
  return nullptr;
}

size_t ConfigBundle::serialize(uint8_t* out, size_t cap) const {
  size_t need = 4;                                   // magic, version, section count
  for (size_t i = 0; i < n_; i++) need += 3 + len_[i];
  need += 2;                                         // crc
  if (!out || cap < need) return 0;

  size_t o = 0;
  out[o++] = MAGIC0;
  out[o++] = MAGIC1;
  out[o++] = VERSION;
  out[o++] = (uint8_t)n_;
  for (size_t i = 0; i < n_; i++) {
    out[o++] = tag_[i];
    out[o++] = (uint8_t)(len_[i] & 0xFF);
    out[o++] = (uint8_t)(len_[i] >> 8);
    if (len_[i]) std::memcpy(out + o, buf_ + off_[i], len_[i]);
    o += len_[i];
  }
  uint16_t crc = crc16(out, o);
  out[o++] = (uint8_t)(crc & 0xFF);
  out[o++] = (uint8_t)(crc >> 8);
  return o;
}

bool ConfigBundle::deserialize(const uint8_t* in, size_t n) {
  if (!in || n < 6) return false;
  if (in[0] != MAGIC0 || in[1] != MAGIC1 || in[2] != VERSION) return false;

  uint16_t want = (uint16_t)in[n - 2] | ((uint16_t)in[n - 1] << 8);
  if (crc16(in, n - 2) != want) return false;        // corrupt: reject as a unit

  size_t count = in[3];
  if (count > MAX_SECTIONS) return false;

  // Walk once to validate every section fits before storing anything.
  size_t o = 4;
  for (size_t i = 0; i < count; i++) {
    if (o + 3 > n - 2) return false;
    uint16_t len = (uint16_t)in[o + 1] | ((uint16_t)in[o + 2] << 8);
    o += 3;
    if (o + len > n - 2) return false;
    o += len;
  }
  if (o != n - 2) return false;                      // trailing junk

  clear();
  o = 4;
  for (size_t i = 0; i < count; i++) {
    uint8_t tag = in[o];
    uint16_t len = (uint16_t)in[o + 1] | ((uint16_t)in[o + 2] << 8);
    o += 3;
    if (!add(tag, in + o, len)) { clear(); return false; }
    o += len;
  }
  return true;
}

} // namespace ls
