#pragma once
#include <M5Unified.h>
#include <cstdio>
#include <cstring>
#include "app.h"
#include "context.h"
#include "screen_manager.h"
#include "../proto/applist.h"
#include "../services/storage.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"

namespace ls {

// Home screen. The grid was designed for a dozen apps and now holds forty, so it
// gained the two things that scale: type-to-filter and favourites. Ordering
// logic lives in the unit-tested AppIndex; this is the rendering and the keys.
//
// Never popped — it is the base of the screen stack, so ESC is free for the
// filter instead of meaning "back".
class Launcher : public App {
public:
  Launcher(App** apps, int count, ScreenManager* sm)
      : apps_(apps), count_(count), sm_(sm) {}

  const char* name() const override { return "LoRa Suite"; }
  const char* callsign() const override { return "HOME"; }
  Cat category() const override { return Cat::Util; }

  // Built after Storage is up so favourites can be restored.
  void begin() {
    for (int i = 0; i < count_; i++) ix_.add(apps_[i]->callsign(), apps_[i]->name());
    if (ctx.store) ctx.store->loadFavorites(ix_);
  }

  void onKey(const KeyEvent& k) override {
    size_t vis = ix_.visible();
    if (k.right)      move(+1);
    else if (k.left)  move(-1);
    else if (k.down)  move(+COLS);
    else if (k.up)    move(-COLS);
    else if (k.enter) {
      if (!vis) return;
      size_t app = ix_.at((size_t)sel_);
      ix_.touch(app, ++useSeq_);
      sm_->push(apps_[app]);
    } else if (k.tab) {
      // Favourite the selected app. Not a letter, because letters are the filter.
      if (!vis) return;
      size_t app = ix_.at((size_t)sel_);
      ix_.toggleFavorite(app);
      if (ctx.store) ctx.store->saveFavorites(ix_);
      keepSelection(app);
    } else if (k.esc) {
      // Clear the filter first; only once there is nothing to clear does ESC
      // switch views, so the common case never surprises.
      if (ix_.filtering()) { ix_.filterClear(); sel_ = 0; }
      else ix_.setView(ix_.view() == AppIndex::VIEW_ALL ? AppIndex::VIEW_RECENT
                                                        : AppIndex::VIEW_ALL);
      clampSel();
    } else if (k.del) {
      ix_.filterPop();
      clampSel();
    } else if (k.ch >= 0x20 && k.ch < 0x7f) {
      ix_.filterPush(k.ch);
      sel_ = 0;
    }
  }

  void draw(M5Canvas& g) override {
    g.fillScreen(theme::BG);
    ui::header(g, *this);
    g.setTextSize(1);
    clampSel();

    const int cw = 56, ch = 30, gap = 2, x0 = 4;
    const bool banner = ix_.filtering() || ix_.view() == AppIndex::VIEW_RECENT;
    const int y0 = ui::BODY_Y + 1 + (banner ? 11 : 0);
    const int rowH = ch + gap;
    const int bodyH = ui::BODY_H - (banner ? 11 : 0);
    const int visRows = bodyH / rowH;
    const int n = (int)ix_.visible();

    if (banner) {
      g.setTextColor(theme::ACCENT, theme::BG);
      char b[40];
      if (ix_.filtering())
        std::snprintf(b, sizeof(b), "/%s_  %d match%s", ix_.filter(), n, n == 1 ? "" : "es");
      else
        std::snprintf(b, sizeof(b), "recent (%d)", n);
      g.drawString(b, 4, ui::BODY_Y + 1);
    }

    if (n == 0) {
      g.setTextColor(theme::MUTED, theme::BG);
      g.drawString("no match  -  ` clears", 6, y0 + 10);
      ui::footer(g);
      return;
    }

    const int totalRows = (n + COLS - 1) / COLS;
    int selRow = sel_ / COLS;
    if (selRow < first_) first_ = selRow;
    if (selRow >= first_ + visRows) first_ = selRow - visRows + 1;
    if (first_ > totalRows - visRows) first_ = totalRows - visRows;
    if (first_ < 0) first_ = 0;

    for (int i = 0; i < n; i++) {
      int r = i / COLS, c = i % COLS;
      if (r < first_ || r >= first_ + visRows) continue;
      size_t app = ix_.at((size_t)i);
      int x = x0 + c * (cw + gap), y = y0 + (r - first_) * rowH;
      bool s = (i == sel_);
      uint16_t col = theme::forCat(apps_[app]->category());
      uint16_t bg = s ? theme::LINE : theme::PANEL;
      g.fillRect(x, y, cw, ch, bg);
      g.drawRect(x, y, cw, ch, s ? col : theme::LINE);
      if (s) g.drawRect(x - 1, y - 1, cw + 2, ch + 2, col);
      apps_[app]->drawIcon(g, x + (cw - 20) / 2, y + 2, s ? col : theme::MUTED);
      // A favourite is marked in the corner rather than by reordering alone, so
      // it is obvious why it sits at the front.
      if (ix_.favorite(app)) g.fillCircle(x + cw - 4, y + 4, 2, theme::ACCENT);
      g.setTextColor(s ? col : theme::MUTED, bg);
      g.setTextDatum(top_center);
      g.drawString(apps_[app]->callsign(), x + cw / 2, y + 22);
      g.setTextDatum(top_left);
    }

    if (visRows < totalRows) {
      g.setTextColor(theme::MUTED, theme::BG);
      char s[10];
      std::snprintf(s, sizeof(s), "%d/%d", sel_ + 1, n);
      ui::textRight(g, ui::SCREEN_W - 4, ui::BODY_Y + 2, s);
    }
    ui::footer(g);
  }

private:
  static const int COLS = 4;
  App** apps_;
  int count_;
  ScreenManager* sm_;
  AppIndex ix_;
  int sel_ = 0;
  int first_ = 0;
  uint32_t useSeq_ = 0;

  void move(int d) {
    int n = (int)ix_.visible();
    if (n <= 0) return;
    sel_ = (sel_ + d % n + n) % n;
  }

  void clampSel() {
    int n = (int)ix_.visible();
    if (n <= 0) { sel_ = 0; return; }
    if (sel_ >= n) sel_ = n - 1;
    if (sel_ < 0) sel_ = 0;
  }

  // Favouriting reorders the grid; follow the app the operator was pointing at
  // rather than leaving the cursor on whatever slid into that slot.
  void keepSelection(size_t app) {
    int p = ix_.positionOf(app);
    if (p >= 0) sel_ = p;
    clampSel();
  }
};

} // namespace ls
