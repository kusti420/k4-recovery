#define CUSTOM_TERMINAL_HOST_TEST
#include <cassert>
#include <cerrno>
#include <algorithm>
#include <cstdlib>

#include "../../recovery_ui/custom_terminal.h"
int main() {
  auto r = terminal::Run("echo out; echo err >&2; exit 3");
  assert(r.output == "out\nerr\n" && r.status == 3 && !r.timed_out);
  r = terminal::Run("cat");  // no stdin: returns at once
  assert(r.status == 0 && r.output.empty());
  struct timespec a{}, b{};
  clock_gettime(CLOCK_MONOTONIC, &a);
  r = terminal::Run("sleep 5 & sleep 5; echo never", 300);
  clock_gettime(CLOCK_MONOTONIC, &b);
  assert(b.tv_sec - a.tv_sec < 2);  // whole process group killed
  assert(r.timed_out && r.status == -1 && r.output.empty());
  r = terminal::Run("yes | head -c 100000", 5000, 1000);
  assert(r.output.size() == 1000 && r.truncated && r.status == 0);
  assert(terminal::Run("exit 0").status == 0);
  // A background child of the command does not outlive the timeout.
  r = terminal::Run("sleep 30 & echo $!; wait", 300);
  pid_t bg = atoi(r.output.c_str());
  assert(r.timed_out && bg > 0);
  usleep(200000);
  assert(kill(bg, 0) != 0 && errno == ESRCH);
}
