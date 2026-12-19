#pragma once
// Draw-cost budgets. They hold for this PC when it is otherwise idle; on a
// loaded host (builds, other checkouts' tests) both wall and CPU time grow
// (run queue, the busy SMT sibling, shared cache), so a timing assert there
// fails good code. TimingQuiet() samples the kernel's count of runnable tasks
// around every measurement; a budget is asserted only when no other task ran.
// Otherwise the test prints "TIMING NOT CHECKED": the counts (fills, blended
// pixels) are still asserted, and they do not depend on load.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

inline double CpuMs() {
  timespec t{};
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

// Runnable tasks on the host right now (this one included).
inline int RunnableTasks() {
  FILE* f = fopen("/proc/stat", "re");
  if (!f) return 1 << 20;
  char line[256];
  int n = 1 << 20;
  while (fgets(line, sizeof(line), f))
    if (sscanf(line, "procs_running %d", &n) == 1) break;
  fclose(f);
  return n;
}

// Most runnable tasks seen at any sample in this process.
inline int& BusiestSample() {
  static int busiest = 0;
  return busiest;
}
inline void SampleLoad() {
  const int n = RunnableTasks();
  if (n > BusiestSample()) BusiestSample() = n;
}
// TIMING_STRICT=1 asserts budgets whatever the load (for a deliberate check).
inline bool TimingQuiet() {
  if (getenv("TIMING_STRICT")) return true;
  return BusiestSample() <= 2;
}
inline void ReportTiming(const char* test) {
  if (!TimingQuiet())
    printf("%s: TIMING NOT CHECKED (up to %d runnable tasks on the host); counts checked\n", test, BusiestSample());
}
