#pragma once
#include <ctime>
#include <sstream>
#include <string>

namespace custom {
constexpr int x(int i) { return 52 + 502 * (i % 2); }
constexpr int y(int i) { return 408 + 388 * (i / 2); }
constexpr int hit(int px, int py) {
  for (int i = 0; i < 8; ++i) {
    if (px >= x(i) && px < x(i) + 474 && py >= y(i) && py < y(i) + 360) return i;
  }
  if (px >= 52 && px < 1028 && py >= 1990 && py < 2350) return 8;
  return -1;
}

struct Activity {
  time_t updated = 0;
  int percent = 0;
  std::string state;
  std::string file;
  long long done = 0;
  long long total = 0;
};

inline Activity activity(const std::string& line, time_t now) {
  std::istringstream input(line);
  time_t timestamp;
  Activity a;
  if (!(input >> timestamp >> a.percent >> a.done >> a.total >> a.state >> a.file) ||
      timestamp < 0 || timestamp > now || a.percent < 0 || a.percent > 100 ||
      a.done < 0 || a.done > a.total) return {};
  if (a.state == "Running" || a.state == "Verifying") {
    if (now - timestamp > 10) a.state = "Stalled";
  } else if ((a.state != "Done" && a.state != "Failed") || now - timestamp > 20) {
    return {};
  }
  a.updated = timestamp;
  return a;
}
inline bool prefer_push(const Activity& task, const Activity& push) {
  if (push.state.empty() || task.state == "Running" || task.state == "Verifying") return false;
  return push.state == "Running" || task.state.empty() || push.updated > task.updated;
}

// One owner for the Activity panel (2026-12-19: startup, adb push and the rest
// each set their own label and colour, and per-file pushes flipped the panel
// between Push/Done/Ready several times a second). Priorities, high first:
// error > install/task > sideload > push > rest (startup or idle). A source
// keeps the panel for kHold s after it was last active, so a lower one cannot
// take it back in between. Pushes less than kPushGap s apart are one push:
// Running with the summed bytes, then Done for kDoneFor s, then rest.
class PanelArbiter {
 public:
  enum Source { kRest = 0, kPush = 1, kSideload = 2, kTask = 3, kError = 4 };
  static constexpr double kHold = 1.5, kPushGap = 2.0, kDoneFor = 3.0;
  struct Pick {
    Source owner = kRest;
    bool held = false;  // source disappeared during its hold interval
    bool push_running = false;  // only for kPush: Running (else Done)
    long long push_bytes = 0;   // all files of this push
  };
  // Explicit transitions take effect immediately, even inside a hold.
  void Retire(Source source) {
    if (owner_ == source) owner_ = kRest;
  }
  void RetireError() { Retire(kError); }
  // active[s] for every source but push; push_line is /tmp/adb.progress as read
  // (empty when missing or stale), push_done its byte count for that file.
  Pick Feed(double now, const bool active[5], const std::string& push_line, long long push_done,
            bool push_running) {
    for (int s = kSideload; s <= kError; ++s)
      if (active[s]) seen_[s] = now;
    // A push is active while its file is Running or its line changed. adbd
    // sums the bytes of pushes less than 2 s apart (recovery_progress.h).
    if (!push_line.empty() && (push_running || push_line != last_line_)) {
      if (!in_push_) in_push_ = true, bytes_ = 0;
      if (push_done > bytes_) bytes_ = push_done;
      seen_[kPush] = now;
    }
    last_line_ = push_line;
    const bool push_live = in_push_ && now - seen_[kPush] < kPushGap;
    const bool push_shown = in_push_ && now - seen_[kPush] < kPushGap + kDoneFor;
    if (in_push_ && !push_shown) in_push_ = false;
    // Highest source active now, or held by the current owner.
    Source want = kRest;
    for (int s = kError; s > kRest; --s) {
      const bool on = s == kPush ? push_shown : active[s];
      if (on) { want = static_cast<Source>(s); break; }
    }
    if (want < owner_ && owner_ != kRest && owner_ != kPush && now - seen_[owner_] < kHold) want = owner_;
    Pick p;
    p.held = want == owner_ && want != kRest && (want == kPush ? push_line.empty() : !active[want]);
    owner_ = want;
    p.owner = owner_;
    p.push_running = push_live;
    p.push_bytes = bytes_;
    return p;
  }

 private:
  Source owner_ = kRest;
  double seen_[5]{-1e9, -1e9, -1e9, -1e9, -1e9};
  std::string last_line_;
  bool in_push_ = false;
  long long bytes_ = 0;
};
}  // namespace custom
