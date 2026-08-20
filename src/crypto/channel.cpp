#include "channel.h"
#include "chacha20.h"
#include "sha256.h"
#include <cstring>
#include <cstdio>

namespace ls {

static const char SALT[] = "lora-suite/channel/v1";
static const char INFO[]  = "chacha20-key";
static const char MINFO[] = "hmac-key";

// Derive one epoch's material. The epoch is folded into the HKDF info string
// rather than the salt so an unrotated channel (epoch 0) keeps deriving exactly
// the keys it always did — turning rotation on is a deliberate break, leaving it
// off must be a no-op.
void Channel::derive(const char* psk, uint32_t epoch, Keys& out) const {
  size_t n = std::strlen(psk);

  char info[40], minfo[40];
  if (epoch == 0) {
    std::memcpy(info, INFO, sizeof(INFO));
    std::memcpy(minfo, MINFO, sizeof(MINFO));
  } else {
    std::snprintf(info, sizeof(info), "%s/e%lu", INFO, (unsigned long)epoch);
    std::snprintf(minfo, sizeof(minfo), "%s/e%lu", MINFO, (unsigned long)epoch);
  }

  hkdf_sha256((const uint8_t*)SALT, sizeof(SALT) - 1, (const uint8_t*)psk, n,
              (const uint8_t*)info, std::strlen(info), out.key, 32);
  hkdf_sha256((const uint8_t*)SALT, sizeof(SALT) - 1, (const uint8_t*)psk, n,
              (const uint8_t*)minfo, std::strlen(minfo), out.macKey, 32);

  uint8_t h[32];
  sha256(out.key, 32, h);
  out.id = h[0] ? h[0] : 1;     // 0 is reserved for the public channel
  out.valid = true;
}

void Channel::setPSK(const char* psk) {
  size_t n = psk ? std::strlen(psk) : 0;
  if (n == 0) { clear(); return; }
  derive(psk, 0, cur_);
  prev_ = Keys{};
  rotating_ = false;
  epoch_ = 0;
  std::memcpy(key_, cur_.key, 32);
  std::memcpy(macKey_, cur_.macKey, 32);
  id_ = cur_.id;
  encrypted_ = true;
}

void Channel::setPSKEpoch(const char* psk, uint32_t epoch) {
  size_t n = psk ? std::strlen(psk) : 0;
  if (n == 0) { clear(); return; }
  if (epoch == 0) { setPSK(psk); return; }

  derive(psk, epoch, cur_);
  derive(psk, epoch - 1, prev_);       // grace for clock skew across a boundary
  rotating_ = true;
  epoch_ = epoch;
  std::memcpy(key_, cur_.key, 32);
  std::memcpy(macKey_, cur_.macKey, 32);
  id_ = cur_.id;
  encrypted_ = true;
}

void Channel::clear() {
  std::memset(key_, 0, sizeof(key_));
  std::memset(macKey_, 0, sizeof(macKey_));
  cur_ = Keys{};
  prev_ = Keys{};
  id_ = 0;
  encrypted_ = false;
  rotating_ = false;
  epoch_ = 0;
}

void Channel::applyWith(Frame& f, const Keys& k) const {
  if (f.len == 0) return;
  uint8_t nonce[12] = {0};
  nonce[0] = f.src & 0xFF;   nonce[1] = f.src >> 8;
  nonce[2] = f.msgid & 0xFF; nonce[3] = f.msgid >> 8;
  chacha20_xor(f.payload, f.len, k.key, nonce, 0);
}

void Channel::apply(Frame& f) const {
  if (!encrypted_) return;
  applyWith(f, cur_);
}

void Channel::tagWith(const Frame& f, const uint8_t* body, uint8_t bodyLen,
                      const Keys& k, uint8_t out[MAC_LEN]) const {
  // Canonical, hop-independent header image. FLAG_MAC is forced on so both sides
  // agree regardless of when the flag is set relative to tagging.
  uint8_t hdr[9] = {
    f.type,
    (uint8_t)(f.flags | FLAG_MAC),
    f.chan,
    (uint8_t)(f.src & 0xFF), (uint8_t)(f.src >> 8),
    (uint8_t)(f.dst & 0xFF), (uint8_t)(f.dst >> 8),
    (uint8_t)(f.msgid & 0xFF), (uint8_t)(f.msgid >> 8),
  };
  Sha256Ctx c;
  uint8_t key[64];
  std::memcpy(key, k.macKey, 32);
  std::memset(key + 32, 0, 32);
  uint8_t ipad[64], opad[64];
  for (int i = 0; i < 64; i++) { ipad[i] = key[i] ^ 0x36; opad[i] = key[i] ^ 0x5c; }

  uint8_t inner[32];
  sha256_init(c);
  sha256_update(c, ipad, 64);
  sha256_update(c, hdr, sizeof(hdr));
  sha256_update(c, &bodyLen, 1);          // length-prefix the body: no splicing
  sha256_update(c, body, bodyLen);
  sha256_final(c, inner);

  uint8_t full[32];
  sha256_init(c);
  sha256_update(c, opad, 64);
  sha256_update(c, inner, 32);
  sha256_final(c, full);

  std::memcpy(out, full, MAC_LEN);        // truncated tag
}

void Channel::tag(const Frame& f, const uint8_t* body, uint8_t bodyLen,
                  uint8_t out[MAC_LEN]) const {
  tagWith(f, body, bodyLen, cur_, out);
}

bool Channel::seal(Frame& f) const {
  if (!encrypted_ || f.len == 0) return true;   // public channel: nothing to do
  if ((size_t)f.len + MAC_LEN > MAX_PAYLOAD) return false;

  f.flags |= FLAG_ENCRYPTED;
  applyWith(f, cur_);                           // encrypt in place
  uint8_t t[MAC_LEN];
  tagWith(f, f.payload, f.len, cur_, t);        // ...then MAC the ciphertext
  std::memcpy(f.payload + f.len, t, MAC_LEN);
  f.len += MAC_LEN;
  f.flags |= FLAG_MAC;
  return true;
}

bool Channel::openWith(Frame& f, const Keys& k) const {
  uint8_t bodyLen = (uint8_t)(f.len - MAC_LEN);
  uint8_t want[MAC_LEN];
  tagWith(f, f.payload, bodyLen, k, want);

  uint8_t diff = 0;                                  // constant-time compare
  for (size_t i = 0; i < MAC_LEN; i++) diff |= (uint8_t)(want[i] ^ f.payload[bodyLen + i]);
  if (diff) return false;

  f.len = bodyLen;
  f.flags &= (uint8_t)~FLAG_MAC;
  applyWith(f, k);                                   // decrypt only after verifying
  return true;
}

bool Channel::open(Frame& f) const {
  if (!(f.flags & FLAG_ENCRYPTED)) {
    // On a keyed channel every frame with a body must be sealed. The channel id in
    // the header is a single cleartext byte, so without this an attacker who has
    // merely *observed* the id could inject unauthenticated TEXT/ALERT/COUNTDOWN
    // straight past the MAC. The len==0 exemption mirrors seal(), which leaves an
    // empty body untouched and therefore never sets the flag.
    return !encrypted_ || f.len == 0;
  }
  if (!encrypted_) return false;                    // keyed frame, but we hold no key
  if (!(f.flags & FLAG_MAC)) return false;          // v3 requires authentication
  if (f.len < MAC_LEN) return false;

  Frame probe = f;
  if (openWith(probe, cur_)) { f = probe; return true; }

  // Fall back to the previous epoch. Without this every rotation boundary would
  // drop in-flight frames and lock out any node whose clock lags.
  if (rotating_ && prev_.valid) {
    Frame p2 = f;
    if (openWith(p2, prev_)) { f = p2; return true; }
  }
  return false;
}

} // namespace ls
