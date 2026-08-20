#include "blackbox.h"
#include <Arduino.h>
#include <esp_system.h>
#include <esp32-hal.h>
#include <esp_task_wdt.h>
#include <esp_core_dump.h>
#include <cstring>
#include "storage.h"
#include "../shell/context.h"

namespace ls {
namespace blackbox {

// RTC-retained breadcrumb. Survives panic / watchdog / software reset, which is
// exactly the set of failures worth recording; a power cut loses it, and that is
// fine because a power cut is not a crash.
RTC_DATA_ATTR static uint32_t s_magic;
RTC_DATA_ATTR static uint32_t s_uptimeSec;
RTC_DATA_ATTR static uint32_t s_heapKb;
RTC_DATA_ATTR static uint16_t s_bootNum;
RTC_DATA_ATTR static char     s_app[6];

static const uint32_t BC_MAGIC = 0x424C4B31;   // "BLK1"
static bool s_safeMode = false;
static bool s_crashed = false;
static uint8_t s_reason = RST_UNKNOWN;

// esp_reset_reason() -> our stable enum. Kept explicit so a stored log keeps its
// meaning even if the IDF enum is renumbered.
static uint8_t mapReason(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON:  return RST_POWERON;
    case ESP_RST_EXT:      return RST_EXT;
    case ESP_RST_SW:       return RST_SW;
    case ESP_RST_PANIC:    return RST_PANIC;
    case ESP_RST_INT_WDT:  return RST_INT_WDT;
    case ESP_RST_TASK_WDT: return RST_TASK_WDT;
    case ESP_RST_WDT:      return RST_WDT;
    case ESP_RST_DEEPSLEEP: return RST_DEEPSLEEP;
    case ESP_RST_BROWNOUT: return RST_BROWNOUT;
    case ESP_RST_SDIO:     return RST_SDIO;
    default:               return RST_UNKNOWN;
  }
}

void begin() {
  if (ctx.store) ctx.store->loadCrashLog(ctx.crashes);

  s_reason = mapReason(esp_reset_reason());
  bool haveBreadcrumb = (s_magic == BC_MAGIC);
  s_crashed = isAbnormalReset(s_reason);

  if (s_crashed) {
    CrashEntry e;
    e.reason = s_reason;

    // A panic writes a core dump to the flash partition the default 8 MB table
    // already provides. The summary gives the faulting PC and task, which is the
    // one thing the RTC breadcrumb cannot know. Watchdog resets write no dump, so
    // an absent summary is normal rather than an error.
    esp_core_dump_summary_t* sum = (esp_core_dump_summary_t*)malloc(sizeof(esp_core_dump_summary_t));
    if (sum) {
      if (esp_core_dump_get_summary(sum) == ESP_OK) {
        e.faultPc = sum->exc_pc;
        std::strncpy(e.task, sum->exc_task, sizeof(e.task) - 1);
        e.task[sizeof(e.task) - 1] = 0;
      }
      free(sum);
    }
    e.bootNum = ctx.crashes.bootNum();          // the boot that just ended
    if (haveBreadcrumb) {
      e.uptimeSec = s_uptimeSec;
      e.heapKb = (uint8_t)(s_heapKb > 255 ? 255 : s_heapKb);
      std::strncpy(e.app, s_app, sizeof(e.app) - 1);
      e.app[sizeof(e.app) - 1] = 0;
    }
    ctx.crashes.add(e);
  }

  // Erase the dump once it has been summarised, so the next panic's summary is
  // this run's and not a stale one from weeks ago.
  if (s_crashed) esp_core_dump_image_erase();

  ctx.crashes.nextBoot();
  if (ctx.store) ctx.store->saveCrashLog(ctx.crashes);

  // Safe mode is decided from the persisted history, so it survives the reboot
  // that would otherwise reset the count.
  s_safeMode = ctx.crashes.recentCrashes(SAFE_MODE_WINDOW) >= SAFE_MODE_CRASHES;

  // Re-arm the breadcrumb for this run.
  s_magic = BC_MAGIC;
  s_uptimeSec = 0;
  s_heapKb = 0;
  s_bootNum = ctx.crashes.bootNum();
  s_app[0] = 0;

  // Watch the Arduino loop task. If loop() stops making progress the chip resets
  // and the next boot records RST_TASK_WDT rather than hanging indefinitely.
  //
  // The framework default is 5 s, which is *shorter than several legitimate
  // operations* — an NTP sync blocks up to 13 s and a slow-data-rate transmission
  // is seconds of airtime — so it is raised here. Leaving it at the default would
  // have turned an ordinary time sync into a reboot.
  esp_task_wdt_init(WDT_TIMEOUT_S, true);
  enableLoopWDT();
}

bool safeMode() { return s_safeMode; }
void clearSafeMode() { s_safeMode = false; }
bool crashedLastRun() { return s_crashed; }
uint8_t lastReason() { return s_reason; }

void breadcrumb(const char* appCallsign) {
  s_uptimeSec = millis() / 1000;
  s_heapKb = ESP.getFreeHeap() / 1024;
  if (appCallsign) {
    std::strncpy(s_app, appCallsign, sizeof(s_app) - 1);
    s_app[sizeof(s_app) - 1] = 0;
  }
}

void feed() { feedLoopWDT(); }

void pause() { disableLoopWDT(); }
void resume() { enableLoopWDT(); }

} // namespace blackbox
} // namespace ls
