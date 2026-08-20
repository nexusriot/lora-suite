#include "applist.h"
#include <cstring>

namespace ls {

static char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

static bool containsFold(const char* hay, const char* needle) {
  if (!hay || !needle || !needle[0]) return true;
  for (size_t i = 0; hay[i]; i++) {
    size_t j = 0;
    while (needle[j] && hay[i + j] && lower(hay[i + j]) == lower(needle[j])) j++;
    if (!needle[j]) return true;
    if (!hay[i + j]) break;
  }
  return false;
}

void AppIndex::add(const char* callsign, const char* name) {
  if (count_ >= CAP) return;
  callsign_[count_] = callsign;
  name_[count_] = name;
  count_++;
  rebuild();
}

bool AppIndex::favorite(size_t app) const { return app < count_ && fav_[app]; }

void AppIndex::setFavorite(size_t app, bool on) {
  if (app >= count_) return;
  fav_[app] = on;
  rebuild();
}

void AppIndex::touch(size_t app, uint32_t seq) {
  if (app >= count_) return;
  used_[app] = seq;
  if (view_ == VIEW_RECENT) rebuild();
}

uint32_t AppIndex::lastUsed(size_t app) const { return app < count_ ? used_[app] : 0; }

bool AppIndex::filterPush(char c) {
  size_t n = std::strlen(filter_);
  if (n >= FILTER_MAX) return false;
  filter_[n] = c;
  filter_[n + 1] = 0;
  rebuild();
  return true;
}

void AppIndex::filterPop() {
  size_t n = std::strlen(filter_);
  if (n) filter_[n - 1] = 0;
  rebuild();
}

void AppIndex::filterClear() {
  filter_[0] = 0;
  rebuild();
}

bool AppIndex::matches(size_t app) const {
  if (view_ == VIEW_RECENT && used_[app] == 0) return false;
  if (!filter_[0]) return true;
  return containsFold(callsign_[app], filter_) || containsFold(name_[app], filter_);
}

void AppIndex::rebuild() {
  visN_ = 0;
  if (view_ == VIEW_RECENT) {
    // Most recently used first — this view exists precisely to be ordered by time.
    for (size_t k = 0; k < count_; k++) {
      size_t best = CAP;
      for (size_t i = 0; i < count_; i++) {
        if (!matches(i)) continue;
        bool taken = false;
        for (size_t j = 0; j < visN_; j++) if (vis_[j] == i) { taken = true; break; }
        if (taken) continue;
        if (best == CAP || used_[i] > used_[best]) best = i;
      }
      if (best == CAP) break;
      vis_[visN_++] = best;
    }
    return;
  }
  // Favourites first, then declaration order. Both passes keep declaration order
  // internally so positions stay predictable.
  for (size_t i = 0; i < count_; i++) if (fav_[i] && matches(i)) vis_[visN_++] = i;
  for (size_t i = 0; i < count_; i++) if (!fav_[i] && matches(i)) vis_[visN_++] = i;
}

int AppIndex::positionOf(size_t app) const {
  for (size_t i = 0; i < visN_; i++) if (vis_[i] == app) return (int)i;
  return -1;
}

size_t AppIndex::serializeFavorites(uint8_t* out, size_t cap) const {
  if (!out || cap < 3) return 0;
  size_t o = 0;
  out[o++] = MAGIC;
  out[o++] = VERSION;
  size_t countAt = o++;
  uint8_t n = 0;
  for (size_t i = 0; i < count_; i++) {
    if (!fav_[i] || !callsign_[i]) continue;
    size_t len = std::strlen(callsign_[i]);
    if (len > 15) len = 15;
    if (o + 1 + len > cap) break;              // ran out: store what fits
    out[o++] = (uint8_t)len;
    std::memcpy(out + o, callsign_[i], len);
    o += len;
    n++;
  }
  out[countAt] = n;
  return o;
}

bool AppIndex::deserializeFavorites(const uint8_t* in, size_t n) {
  if (!in || n < 3) return false;
  if (in[0] != MAGIC || in[1] != VERSION) return false;
  uint8_t entries = in[2];

  // Validate the whole blob before mutating anything, so a truncated record
  // cannot leave half the favourites applied.
  size_t o = 3;
  for (uint8_t e = 0; e < entries; e++) {
    if (o >= n) return false;
    uint8_t len = in[o++];
    if (len == 0 || len > 15 || o + len > n) return false;
    o += len;
  }

  for (size_t i = 0; i < count_; i++) fav_[i] = false;
  o = 3;
  for (uint8_t e = 0; e < entries; e++) {
    uint8_t len = in[o++];
    char cs[16];
    std::memcpy(cs, in + o, len);
    cs[len] = 0;
    o += len;
    for (size_t i = 0; i < count_; i++)
      if (callsign_[i] && std::strcmp(callsign_[i], cs) == 0) { fav_[i] = true; break; }
  }
  rebuild();
  return true;
}

} // namespace ls
