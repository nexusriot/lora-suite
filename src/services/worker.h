#pragma once
#include <cstdint>
#include <cstddef>

namespace ls {

// A job queue on the second CPU core.
//
// The ESP32-S3 has two cores; Arduino pins everything to core 1 and NimBLE keeps
// mostly to core 0, so until now half the chip sat idle while the loop that also
// drains the radio did SD writes and pixel conversion inline. This moves that
// kind of work off the critical path.
//
// Deliberately narrow: one job at a time, no priorities, no cancellation. A
// general threading layer would need every service to be thread-safe; a single
// slot for self-contained work needs only the SPI mutex that already exists.
namespace worker {

using Job = void (*)(void* arg);

void begin();                       // spawn the core-0 task
bool submit(Job job, void* arg);    // false when a job is already running
bool busy();
uint32_t completed();

} // namespace worker
} // namespace ls
