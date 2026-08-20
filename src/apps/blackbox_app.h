#pragma once
#include <M5Unified.h>
#include <Arduino.h>
#include <cstdio>
#include "../shell/app.h"
#include "../shell/context.h"
#include "../services/blackbox.h"
#include "../services/storage.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"

namespace ls {

// Reads the crash history back out: how previous runs ended, how long they lasted,
// which screen was open and how much heap was left. Without this a reset leaves no
// trace at all — the device just comes back up and the fault is invisible.
class BlackboxApp : public App {
public:
  const char* name() const override { return "Blackbox"; }
  const char* callsign() const override { return "BBX"; }
  Cat category() const override { return Cat::Util; }

  void drawIcon(M5Canvas& g, int x, int y, uint16_t c) override {   // flight recorder
    g.drawRect(x + 2, y + 6, 16, 10, c);
    g.fillRect(x + 4, y + 8, 4, 6, c);
    g.drawLine(x + 10, y + 10, x + 16, y + 10, c);
    g.drawLine(x + 10, y + 13, x + 16, y + 13, c);
    g.drawLine(x + 6, y + 6, x + 6, y + 3, c);
  }

  void onKey(const KeyEvent& k) override {
    size_t n = ctx.crashes.size();
    if (k.down && n && sel_ + 1 < (int)n) sel_++;
    else if (k.up && sel_ > 0) sel_--;
    else if (k.ch == 's') { blackbox::clearSafeMode(); }
    else if (k.ch == 'c') { confirm_ = true; }
    else if (k.enter && confirm_) {
      uint16_t boot = ctx.crashes.bootNum();
      ctx.crashes.clear();
      ctx.crashes.setBootNum(boot);      // keep the boot counter: it is not a crash record
      if (ctx.store) ctx.store->saveCrashLog(ctx.crashes);
      confirm_ = false;
      sel_ = 0;
    }
  }

  void draw(M5Canvas& g) override {
    g.fillScreen(theme::BG);
    ui::header(g, *this);
    g.setTextSize(1);

    char s[44];
    int y = ui::BODY_Y + 2;

    if (blackbox::safeMode()) {
      g.setTextColor(theme::CRIT, theme::BG);
      g.drawString("SAFE MODE - repeated crashes", 6, y);
    } else if (blackbox::crashedLastRun()) {
      g.setTextColor(theme::WARN, theme::BG);
      std::snprintf(s, sizeof(s), "last run ended: %s", resetReasonName(blackbox::lastReason()));
      g.drawString(s, 6, y);
    } else {
      g.setTextColor(theme::GOOD, theme::BG);
      std::snprintf(s, sizeof(s), "clean boot (%s)", resetReasonName(blackbox::lastReason()));
      g.drawString(s, 6, y);
    }
    y += 12;

    g.setTextColor(theme::MUTED, theme::BG);
    std::snprintf(s, sizeof(s), "boot #%u   %u recorded",
                  (unsigned)ctx.crashes.bootNum(), (unsigned)ctx.crashes.size());
    g.drawString(s, 6, y); y += 13;

    size_t n = ctx.crashes.size();
    if (n == 0) {
      g.setTextColor(theme::MUTED, theme::BG);
      g.drawString("no crashes recorded", 6, y);
    } else {
      // Window the list around the selection, launcher-style.
      const int ROWS = 3;   // a selected row can take two lines (PC + task)
      int start = sel_ >= ROWS ? sel_ - ROWS + 1 : 0;
      for (int i = start; i < (int)n && i < start + ROWS; i++) {
        const CrashEntry& e = ctx.crashes.at((size_t)i);
        bool cur = i == sel_;
        g.setTextColor(cur ? theme::ACCENT : theme::TEXT, theme::BG);
        g.drawString(cur ? ">" : " ", 2, y);
        std::snprintf(s, sizeof(s), "#%u %s", (unsigned)e.bootNum, resetReasonName(e.reason));
        g.drawString(s, 10, y);
        g.setTextColor(cur ? theme::TEXT : theme::MUTED, theme::BG);
        std::snprintf(s, sizeof(s), "%lus %s %uk",
                      (unsigned long)e.uptimeSec, e.app[0] ? e.app : "?", (unsigned)e.heapKb);
        g.drawString(s, 130, y);
        y += 11;
        // The faulting address, when a core dump was written — look it up with
        // addr2line against the build's firmware.elf.
        if (cur && e.faultPc) {
          g.setTextColor(theme::WARN, theme::BG);
          std::snprintf(s, sizeof(s), "   pc %08lx  %s", (unsigned long)e.faultPc, e.task);
          g.drawString(s, 10, y);
          y += 11;
        }
      }
    }

    int sy = ui::SCREEN_H - ui::FOOTER_H - 12;
    g.drawFastHLine(0, sy - 2, ui::SCREEN_W, theme::LINE);
    g.setTextColor(confirm_ ? theme::CRIT : theme::MUTED, theme::BG);
    g.drawString(confirm_ ? "Enter to erase the log" : "c=clear  s=leave safe mode", 4, sy);
    ui::footer(g);
  }

private:
  int sel_ = 0;
  bool confirm_ = false;
};

} // namespace ls
