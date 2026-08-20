#include "power.h"
#include <M5Cardputer.h>
#include <Arduino.h>
#include <WiFi.h>
#include <esp_sleep.h>
#include "storage.h"
#include "lora_service.h"
#include "../hal/pins.h"
#include "../shell/context.h"
#include "../shell/ble_bridge.h"

namespace ls {
namespace power {

static uint8_t  s_state = PWR_BALANCED;
static uint8_t  s_userBrightness = 26;   // what the operator set in Settings
static bool     s_screenOn = true;
static uint32_t s_lastInput = 0;
static bool     s_sleepEnabled = false;
static uint32_t s_sleeps = 0, s_sleptMs = 0;

// A key within this window counts as "the operator is using the device", which
// vetoes sleeping regardless of the plan.
static const uint32_t INPUT_ACTIVE_MS = 3000;

static void applyBrightness() {
  PowerPlan p = powerPlanFor(s_state);
  uint16_t b = (uint16_t)s_userBrightness * p.brightnessPct / 100;
  M5Cardputer.Display.setBrightness(s_screenOn ? (uint8_t)b : 0);
}

void begin() {
  uint8_t vol;
  if (ctx.store) ctx.store->loadSettings(s_userBrightness, vol);
  s_lastInput = millis();
  setState(s_state);
}

void refreshUserBrightness() {
  uint8_t vol;
  if (ctx.store) ctx.store->loadSettings(s_userBrightness, vol);
  applyBrightness();
}

uint8_t state() { return s_state; }
bool screenOn() { return s_screenOn; }
uint32_t sleeps() { return s_sleeps; }
uint32_t sleptMs() { return s_sleptMs; }
bool sleepEnabled() { return s_sleepEnabled; }
void setSleepEnabled(bool on) { s_sleepEnabled = on; }

void setState(uint8_t st) {
  s_state = st;
  PowerPlan p = powerPlanFor(st);
  setCpuFrequencyMhz(p.cpuMhz);
  applyBrightness();
  if (ctx.lora) ctx.lora->setRxDutyCycle(p.radioDutyCycle);
}

void wake() {
  if (!s_screenOn) {
    s_screenOn = true;
    applyBrightness();
  }
  s_lastInput = millis();
}

void noteInput() { wake(); }

static void blankIfIdle() {
  PowerPlan p = powerPlanFor(s_state);
  if (p.screenOffSec == 0 || !s_screenOn) return;
  if (millis() - s_lastInput < (uint32_t)p.screenOffSec * 1000) return;
  s_screenOn = false;
  applyBrightness();
}

// Everything that could make sleeping the wrong call right now, gathered for the
// pure predicate to judge.
static SleepGate gate() {
  PowerPlan p = powerPlanFor(s_state);
  SleepGate g;
  g.policyAllows = s_sleepEnabled && p.allowLightSleep;
  g.bleActive = ble::enabled();
  g.wifiActive = WiFi.getMode() != WIFI_OFF;
  g.txPending = ctx.lora && ctx.lora->queueDepth() > 0;
  g.userActive = (millis() - s_lastInput) < INPUT_ACTIVE_MS;
  g.radioBusy = ctx.lora && ctx.lora->rxOnly();   // a foreign-protocol app owns it
  return g;
}

void loop() {
  blankIfIdle();

  if (!mayLightSleep(gate())) return;

  // Timer wake paces the loop; DIO1 wakes us the instant the radio has a packet,
  // so duty-cycled reception still delivers promptly.
  esp_sleep_enable_timer_wakeup((uint64_t)LIGHT_SLEEP_MS * 1000ULL);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)pins::LORA_DIO1, 1);

  uint32_t before = millis();
  esp_light_sleep_start();
  uint32_t slept = millis() - before;

  // A DIO1 edge during sleep is consumed by the wake logic, so RadioLib's
  // edge-triggered ISR never fires and the received packet would be stranded in
  // the radio. Re-check the line by level instead of trusting the interrupt.
  if (ctx.lora) ctx.lora->pollIrq();

  s_sleeps++;
  s_sleptMs += slept;
}

} // namespace power
} // namespace ls
