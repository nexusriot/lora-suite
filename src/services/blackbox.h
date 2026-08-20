#pragma once
#include <cstdint>
#include "../proto/crashlog.h"

namespace ls {

// Blackbox: watchdog, crash recorder and safe mode.
//
// The mechanism is a breadcrumb kept in RTC memory — which survives a panic, a
// watchdog reset and a software reset, though not a power cut. The running
// firmware updates it cheaply (uptime, foreground app, free heap); at the next
// boot, if the reset reason says the previous run ended badly, the breadcrumb
// becomes a CrashLog entry telling you *where* it died, not just that it did.
//
// The task watchdog then covers the other failure mode: a main loop that stops
// making progress. Without it a wedged loop just hangs forever with the last frame
// on screen; with it the chip resets and the reason is recorded.
namespace blackbox {

// Read the reset reason and the breadcrumb, append an entry if the last run ended
// abnormally, bump the boot counter, and decide whether to enter safe mode. Call
// early in setup(), after Storage::begin() so the log can be loaded and saved.
void begin();

// Repeated crashes bring the node up with the risky subsystems left off — a
// crash-looping device that still relays is worth more than one stuck rebooting.
bool safeMode();
void clearSafeMode();          // operator override from the Blackbox screen

// Update the RTC breadcrumb. Cheap; call once per loop with the foreground app's
// callsign.
void breadcrumb(const char* appCallsign);

// Feed the task watchdog. Call at the end of each loop. (The Arduino loop task
// also feeds it at the top of every iteration, so this is belt-and-braces.)
void feed();

// Suspend / resume watchdog supervision around an operation that legitimately
// blocks for longer than the timeout and cannot be broken up or fed from inside —
// an SD format, for instance. Everything else should feed instead of pausing:
// pausing means a genuine wedge inside that window goes uncaught.
void pause();
void resume();

// The configured timeout. Set well above the longest legitimate blocking
// operation — an NTP sync waits up to 13 s, and a 200-byte frame at SF12/BW62.5
// is several seconds of airtime — while still catching a truly wedged loop.
constexpr uint32_t WDT_TIMEOUT_S = 20;

// True when the previous run ended abnormally — the Blackbox screen highlights it
// so a crash is not silently forgotten after a reboot.
bool crashedLastRun();
uint8_t lastReason();

} // namespace blackbox
} // namespace ls
