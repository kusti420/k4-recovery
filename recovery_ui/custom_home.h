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
}  // namespace custom
