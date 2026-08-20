#pragma once
#include <M5Unified.h>
#include <cstdio>
#include "../shell/app.h"
#include "../shell/context.h"
#include "../services/uplink.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"

namespace ls {

// Uplink control panel. When ON, every packet heard is re-encoded to its on-air
// bytes and streamed as one JSON line (see main.cpp gatewayEmit) — always to the
// USB serial console, and additionally to an MQTT broker when the WiFi uplink is
// enabled. Our own frames are tagged "ls"; foreign packets heard while a
// Meshtastic app has the radio are tagged "mt", so one stream carries both.
//
// Runs in the background via the RX chokepoint, so it can be left on while using
// other apps. Note that WiFi and BLE share the 2.4 GHz radio — running the MQTT
// uplink and the phone bridge together degrades both.
class Gateway : public App {
public:
  const char* name() const override { return "Gateway"; }
  const char* callsign() const override { return "GW"; }
  Cat category() const override { return Cat::Util; }

  void drawIcon(M5Canvas& g, int x, int y, uint16_t c) override {   // uplink tower
    g.drawLine(x + 10, y + 18, x + 10, y + 8, c);
    g.drawLine(x + 10, y + 8, x + 5, y + 3, c);
    g.drawLine(x + 10, y + 8, x + 15, y + 3, c);
    g.fillCircle(x + 10, y + 8, 2, c);
    g.drawCircle(x + 10, y + 8, 6, c);
  }

  void onKey(const KeyEvent& k) override {
    if (k.enter) {
      ctx.gatewayOn = !ctx.gatewayOn;
      if (!ctx.gatewayOn) uplink::enable(false);   // no capture, nothing to publish
    } else if (k.ch == 'm') {
      // The broker uplink only makes sense while capturing, so turning it on turns
      // capture on too rather than silently doing nothing.
      bool on = !uplink::enabled();
      if (on) ctx.gatewayOn = true;
      uplink::enable(on);
      // enable() refuses with no broker configured; report that rather than
      // leaving the toggle looking broken.
      noBroker_ = on && !uplink::enabled();
    } else if (k.ch == 'c') {
      ctx.gatewaySent = 0;
    }
  }

  void draw(M5Canvas& g) override {
    g.fillScreen(theme::BG);
    ui::header(g, *this);
    g.setTextSize(1);

    int y = ui::BODY_Y + 2;
    g.setTextColor(ctx.gatewayOn ? theme::GOOD : theme::MUTED, theme::BG);
    g.setTextSize(2);
    g.drawString(ctx.gatewayOn ? "UPLINK ON" : "UPLINK OFF", 6, y);
    g.setTextSize(1);
    y += 22;

    char s[44];
    g.setTextColor(theme::TEXT, theme::BG);
    std::snprintf(s, sizeof(s), "sent %lu   rx %lu",
                  (unsigned long)ctx.gatewaySent, (unsigned long)ctx.rxCount);
    g.drawString(s, 6, y); y += 12;

    g.setTextColor(theme::MUTED, theme::BG);
    g.drawString("USB JSON -> lorakit dissect", 6, y); y += 13;

    // MQTT uplink status
    uplink::State st = uplink::state();
    uint16_t col = st == uplink::UP_READY ? theme::GOOD
                 : st == uplink::UP_BACKOFF ? theme::CRIT
                 : uplink::enabled() ? theme::WARN : theme::MUTED;
    g.setTextColor(col, theme::BG);
    std::snprintf(s, sizeof(s), "MQTT %s", uplink::stateName());
    g.drawString(s, 6, y); y += 12;

    g.setTextColor(theme::MUTED, theme::BG);
    if (uplink::enabled()) {
      std::snprintf(s, sizeof(s), "pub %lu  drop %lu%s",
                    (unsigned long)uplink::sent(), (unsigned long)uplink::dropped(),
                    uplink::lastError() ? "  refused" : "");
    } else {
      std::snprintf(s, sizeof(s), noBroker_ ? "no broker set (use the phone app)"
                                             : "m: publish to broker (WiFi)");
    }
    g.drawString(s, 6, y); y += 13;

    g.setTextColor(theme::MUTED, theme::BG);
    g.drawString("Enter=capture  m=MQTT  c=clear", 6, y);

    ui::footer(g);
  }

private:
  bool noBroker_ = false;
};

} // namespace ls
