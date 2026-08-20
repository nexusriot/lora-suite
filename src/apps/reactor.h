#pragma once
#include <M5Unified.h>
#include <Arduino.h>
#include <cstdio>
#include "../shell/app.h"
#include "../shell/context.h"
#include "../shell/net.h"
#include "../services/power.h"
#include "../services/lora_service.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"

namespace ls {

// Battery-aware power state machine. Picks a state from the cell level (with
// hysteresis so it does not oscillate) and hands it to the power service, which
// applies the plan: CPU clock, backlight, screen blanking, radio receive
// duty-cycling and — when the operator opts in — CPU light sleep. On entering
// Survival it broadcasts a low-power ALERT so the squad knows a node is about to
// go quiet.
//
// The policy itself lives in proto/powerpolicy.h and is unit-tested; this screen
// is the control surface.
class Reactor : public App {
public:
  const char* name() const override { return "Reactor"; }
  const char* callsign() const override { return "PWR"; }
  Cat category() const override { return Cat::Util; }

  void drawIcon(M5Canvas& g, int x, int y, uint16_t c) override {   // battery + bolt
    g.drawRoundRect(x + 2, y + 5, 14, 11, 2, c);
    g.fillRect(x + 16, y + 8, 2, 5, c);
    g.fillTriangle(x + 10, y + 6, x + 6, y + 12, x + 9, y + 12, c);
    g.fillTriangle(x + 8, y + 15, x + 12, y + 9, x + 9, y + 9, c);
  }

  void onEnter() override { power::setState(ctx.power); }

  void onKey(const KeyEvent& k) override {
    if (k.ch == 'a') manual_ = false;
    else if (k.ch == 's') power::setSleepEnabled(!power::sleepEnabled());
    else if (k.up) { manual_ = true; if (ctx.power > PWR_PERF) enter((PowerState)(ctx.power - 1)); }
    else if (k.down) { manual_ = true; if (ctx.power < PWR_SURVIVAL) enter((PowerState)(ctx.power + 1)); }
  }

  uint16_t backgroundPeriodMs() const override { return 3000; }

  void background() override {
    uint32_t now = millis();
    if (now - lastEval_ < 3000) return;
    lastEval_ = now;
    if (manual_) return;
    int b = M5.Power.getBatteryLevel();
    if (b < 0) return;                       // unknown battery: hold state
    uint8_t target = classifyBattery(b);
    if (shouldChangeState(ctx.power, target, b)) enter((PowerState)target);
  }

  void draw(M5Canvas& g) override {
    g.fillScreen(theme::BG);
    ui::header(g, *this);
    g.setTextSize(1);
    int y = ui::BODY_Y + 4;
    char s[44];

    PowerPlan p = powerPlanFor(ctx.power);
    uint16_t c = ctx.power == PWR_SURVIVAL ? theme::CRIT
               : ctx.power == PWR_ENDURANCE ? theme::WARN : theme::GOOD;
    g.setTextColor(c, theme::BG);
    std::snprintf(s, sizeof(s), "state: %s", powerStateName(ctx.power));
    g.drawString(s, 6, y); y += 14;

    g.setTextColor(theme::TEXT, theme::BG);
    std::snprintf(s, sizeof(s), "battery %d%%   mode %s",
                  M5.Power.getBatteryLevel(), manual_ ? "MANUAL" : "auto");
    g.drawString(s, 6, y); y += 12;

    std::snprintf(s, sizeof(s), "cpu %uMHz  bright %u%%", p.cpuMhz, p.brightnessPct);
    g.drawString(s, 6, y); y += 12;

    // What the plan is actually doing, rather than only what it is called.
    g.setTextColor(theme::MUTED, theme::BG);
    if (p.screenOffSec) std::snprintf(s, sizeof(s), "screen off %us idle", p.screenOffSec);
    else std::snprintf(s, sizeof(s), "screen always on");
    g.drawString(s, 6, y); y += 11;

    std::snprintf(s, sizeof(s), "radio %s", p.radioDutyCycle ? "duty-cycled RX" : "always listening");
    g.drawString(s, 6, y); y += 11;

    if (power::sleepEnabled()) {
      g.setTextColor(p.allowLightSleep ? theme::GOOD : theme::MUTED, theme::BG);
      std::snprintf(s, sizeof(s), "sleep ON  %lux  %lus total",
                    (unsigned long)power::sleeps(), (unsigned long)(power::sleptMs() / 1000));
    } else {
      g.setTextColor(theme::MUTED, theme::BG);
      std::snprintf(s, sizeof(s), "sleep off (s to enable)");
    }
    g.drawString(s, 6, y); y += 13;

    g.setTextColor(theme::MUTED, theme::BG);
    g.drawString("up/down override  a:auto  s:sleep", 6, y);
    ui::footer(g);
  }

private:
  bool manual_ = false;
  uint32_t lastEval_ = 0;

  void enter(PowerState p) {
    bool toSurvival = (p == PWR_SURVIVAL && ctx.power != PWR_SURVIVAL);
    ctx.power = p;
    power::setState(p);
    if (toSurvival) {
      Frame f = makeAlert(ALERT_LOWPWR, "LOWPWR");
      netSend(f, true);
    }
  }
};

} // namespace ls
