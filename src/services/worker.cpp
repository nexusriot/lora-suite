#include "worker.h"
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <atomic>

namespace ls {
namespace worker {

static TaskHandle_t s_task = nullptr;
static std::atomic<bool> s_pending{false};
static std::atomic<uint32_t> s_done{0};
static Job   s_job = nullptr;
static void* s_arg = nullptr;

static void taskFn(void*) {
  for (;;) {
    if (s_pending.load(std::memory_order_acquire)) {
      if (s_job) s_job(s_arg);
      s_job = nullptr;
      s_arg = nullptr;
      s_done.fetch_add(1, std::memory_order_relaxed);
      s_pending.store(false, std::memory_order_release);   // publishes the work above
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

void begin() {
  if (s_task) return;
  // Core 0 alongside the BLE host. 4 KB is enough for the SD/BMP path; priority 1
  // keeps it below the radio and BLE work on the other core.
  xTaskCreatePinnedToCore(taskFn, "ls-worker", 4096, nullptr, 1, &s_task, 0);
}

bool submit(Job job, void* arg) {
  if (!s_task || !job) return false;
  if (s_pending.load(std::memory_order_acquire)) return false;
  s_job = job;
  s_arg = arg;
  s_pending.store(true, std::memory_order_release);
  return true;
}

bool busy() { return s_pending.load(std::memory_order_acquire); }
uint32_t completed() { return s_done.load(std::memory_order_relaxed); }

} // namespace worker
} // namespace ls
