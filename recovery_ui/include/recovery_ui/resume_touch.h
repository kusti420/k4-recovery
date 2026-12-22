#pragma once
#define K4_RESUME_TOUCH 1
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <ctime>

namespace resume_touch {
// AROMA stops recovery while it owns the display. evdev keeps a separate
// queue for each reader, including recovery. Discard its copy of those taps.
inline std::atomic<int64_t> cutoff{0};
static_assert(decltype(cutoff)::is_always_lock_free);
inline void OnContinue(int) {
  const int saved = errno;
  timespec now{};
  if (clock_gettime(CLOCK_MONOTONIC, &now) == 0)
    cutoff.store(int64_t(now.tv_sec) * 1000000 + now.tv_nsec / 1000);
  errno = saved;
}
}  // namespace resume_touch
