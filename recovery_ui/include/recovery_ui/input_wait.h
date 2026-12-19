#pragma once
// When RecoveryUI::WaitInputEvent wakes up without input. The screen dims at
// every multiple of the "Dim screen" time (NORMAL -> DIMMED -> OFF); the input
// timeout that lets recovery reboot an unattended phone stays at the stock
// 120 s whatever the dim time is (0 = never dim).
namespace input_wait {

constexpr int kTimeoutSec = 120;

// Seconds to wait from |idle| seconds without input to the next dim step or
// timeout mark, whichever comes first. Always > 0.
inline int NextWakeSec(int idle, int dim_sec) {
  if (idle < 0) idle = 0;
  int next = (idle / kTimeoutSec + 1) * kTimeoutSec;
  if (dim_sec > 0) {
    const int dim_mark = (idle / dim_sec + 1) * dim_sec;
    if (dim_mark < next) next = dim_mark;
  }
  return next - idle;
}

// A dim step is due once |idle| reached the next multiple of the dim time
// after the last step taken at |last_step_idle| (-1: none yet).
inline bool DimDue(int idle, int dim_sec, int last_step_idle) {
  if (dim_sec <= 0) return false;
  const int done = last_step_idle < 0 ? 0 : last_step_idle / dim_sec;
  return idle / dim_sec > done;
}

inline bool TimedOut(int idle) { return idle >= kTimeoutSec; }

}  // namespace input_wait
