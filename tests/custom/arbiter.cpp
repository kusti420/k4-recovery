// Activity panel arbiter: a scripted timeline must give a calm panel.
// 50 small pushes 100 ms apart, idle across the 120 s mark, then a sideload.
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
#include "../../recovery_ui/custom_home.h"

using Arb = custom::PanelArbiter;
struct Look { int owner; bool running; bool operator!=(const Look& o) const { return owner != o.owner || running != o.running; } };

int main() {
  Arb arb;
  std::vector<std::pair<double, Look>> changes;
  Look cur{-1, false};
  long long shown = 0;
  for (int tick = 0; tick < 200 * 20; ++tick) {  // 200 s in 50 ms ticks
    const double t = tick * 0.05;
    bool active[5]{};
    std::string line;
    long long done = 0;
    bool running = false;
    // Pushes at 10.0, 10.1, ... 14.9 s: Running for 60 ms, then Done (line kept 20 s).
    if (t >= 10 && t < 15 + 20) {
      const int k = std::min(49, static_cast<int>((t - 10) / 0.1));
      const double in = t - 10 - k * 0.1;
      running = t < 15 && in < 0.06;
      done = 4096LL * (k + 1);  // adbd sums pushes < 2 s apart
      line = std::to_string(10 + static_cast<int>(10 + k * 0.1)) + " " + std::to_string(k) + (running ? " Running" : " Done");
    }
    if (t >= 150) active[Arb::kSideload] = true;  // sideload after the 120 s mark
    const auto p = arb.Feed(t, active, line, done, running);
    if (p.owner == Arb::kPush) shown = p.push_bytes;
    Look l{p.owner, p.owner == Arb::kPush && p.push_running};
    if (l != cur) changes.push_back({t, l}), cur = l;
  }
  for (auto& [t, l] : changes) printf("  %6.2f owner %d %s\n", t, l.owner, l.running ? "running" : "");
  // rest, push running, push done, rest, sideload
  assert(changes.size() <= 5);
  for (size_t i = 1; i + 1 < changes.size(); ++i) assert(changes[i + 1].first - changes[i].first >= 1.0);
  assert(shown == 50 * 4096);  // the whole push, not the last file
  // Hold: a higher source that just ended keeps the panel 1.5 s against a lower one.
  Arb h;
  bool on[5]{};
  on[Arb::kTask] = true;
  assert(h.Feed(0, on, "", 0, false).owner == Arb::kTask);
  on[Arb::kTask] = false;
  on[Arb::kSideload] = true;
  assert(h.Feed(1.0, on, "", 0, false).owner == Arb::kTask);
  assert(h.Feed(1.6, on, "", 0, false).owner == Arb::kSideload);
  on[Arb::kError] = true;  // a higher one takes it at once
  assert(h.Feed(1.65, on, "", 0, false).owner == Arb::kError);
  puts("PASS arbiter: calm panel over pushes, 120 s and a sideload");
}
