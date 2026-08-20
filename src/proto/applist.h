#pragma once
#include <cstdint>
#include <cstddef>

namespace ls {

// Launcher index: filtering, favourites and recents over the app list.
//
// The grid was designed for a dozen apps and now holds forty, so finding one
// means paging. This adds the two things that scale — type-to-filter and
// favourites — plus a recents *view*.
//
// Deliberately NOT done: reordering the main grid by recency. Muscle memory is
// the whole value of a fixed grid; an order that shuffles under you costs more
// than it saves. Favourites move to the front because the operator asked them
// to, which is a change they can predict.
class AppIndex {
public:
  static const size_t CAP = 64;
  static const size_t FILTER_MAX = 12;

  enum View : uint8_t { VIEW_ALL = 0, VIEW_RECENT = 1 };

  void add(const char* callsign, const char* name);
  size_t count() const { return count_; }

  bool favorite(size_t app) const;
  void setFavorite(size_t app, bool on);
  void toggleFavorite(size_t app) { setFavorite(app, !favorite(app)); }

  // Record that an app was opened. `seq` is any monotonically increasing value
  // (a counter is enough — this needs an order, not a clock).
  void touch(size_t app, uint32_t seq);
  uint32_t lastUsed(size_t app) const;

  void setView(View v) { view_ = v; rebuild(); }
  View view() const { return view_; }

  // Type-to-filter. Case-insensitive substring over callsign and name. Returns
  // false when the buffer is full so the caller can beep rather than silently
  // ignore the keystroke.
  bool filterPush(char c);
  void filterPop();
  void filterClear();
  const char* filter() const { return filter_; }
  bool filtering() const { return filter_[0] != 0; }

  // The filtered/ordered result: `visible()` entries, each mapping back to the
  // index the app was added under.
  size_t visible() const { return visN_; }
  size_t at(size_t vi) const { return vi < visN_ ? vis_[vi] : 0; }

  // Where `app` sits in the current view, or -1 when filtered out. Lets the
  // caller keep the selection on the same app across a filter change.
  int positionOf(size_t app) const;

  // Favourites survive reboots, keyed by callsign so adding or reordering apps
  // in main.cpp cannot silently re-point them at the wrong screen.
  size_t serializeFavorites(uint8_t* out, size_t cap) const;
  bool   deserializeFavorites(const uint8_t* in, size_t n);

private:
  static const uint8_t MAGIC = 0xFA;
  static const uint8_t VERSION = 1;

  const char* callsign_[CAP] = {nullptr};
  const char* name_[CAP] = {nullptr};
  bool        fav_[CAP] = {false};
  uint32_t    used_[CAP] = {0};
  size_t      count_ = 0;

  char   filter_[FILTER_MAX + 1] = {0};
  View   view_ = VIEW_ALL;
  size_t vis_[CAP] = {0};
  size_t visN_ = 0;

  void rebuild();
  bool matches(size_t app) const;
};

} // namespace ls
