#pragma once
#include <cstdint>
#include "../proto/powerpolicy.h"

namespace ls {

// Applies a PowerPlan to the hardware: CPU clock, display backlight and blanking,
// the radio's receive duty cycle, and CPU light sleep.
//
// What changed from the old Reactor, which only scaled the clock and brightness:
//  - The screen blanks after an idle timeout and the frame is not even composited
//    while it is off, which saves the backlight *and* the SPI traffic.
//  - The radio can duty-cycle its receiver in hardware.
//  - The CPU can light-sleep between ticks.
//  - Brightness is a percentage of whatever the user chose in Settings rather than
//    an absolute value that overwrote it.
namespace power {

void begin();                       // pick up the user's brightness from Settings
void setState(uint8_t state);       // apply the plan for a PowerState
uint8_t state();

// Re-read the user's brightness preference (call after Settings changes it), and
// re-apply the current plan on top.
void refreshUserBrightness();

void noteInput();                   // any key: wake the screen, defer blanking
bool screenOn();
void wake();                        // force the display back on

// Light sleep is OFF by default and must be turned on explicitly.
//
// The reason is not caution for its own sake: on this chip a light sleep can drop
// the USB-Serial-JTAG link that is also the debug console, and the keyboard
// controller's interrupt line does not fire on this unit, so wake-ups are timer
// driven and key latency rises to the sleep quantum. Both are acceptable trade-offs
// in the field and bad ones on the bench, so the operator chooses.
void setSleepEnabled(bool on);
bool sleepEnabled();

void loop();                        // blanking timer + the light-sleep decision

uint32_t sleeps();                  // how many light sleeps were entered
uint32_t sleptMs();                 // cumulative time spent asleep

} // namespace power
} // namespace ls
