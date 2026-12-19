#pragma once
// ADB sideload state shared between recovery (waiting, result), minadbd's fuse
// server (bytes received) and the Activity panel. One line in a tmpfs file:
//   <unix time> <state> <done bytes> <total bytes> <name> <message...>
// state: Waiting, Receiving, Done, Failed. Header only so the host tests build it.
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

#include <cstdint>
#include <ctime>
#include <sstream>
#include <string>

namespace sideload_status {

inline const char* Path() { return "/tmp/sideload.progress"; }

struct Status {
  std::string state, name, message;
  long long done = 0, total = 0;
  time_t updated = 0;
};

inline std::string Format(const Status& s, time_t now) {
  std::string name = s.name.empty() ? "package" : s.name;
  for (char& c : name) if (c == ' ' || c == '\n') c = '_';
  std::string message = s.message;
  for (char& c : message) if (c == '\n') c = ' ';
  return std::to_string(now) + " " + s.state + " " + std::to_string(s.done) + " " +
         std::to_string(s.total) + " " + name + " " + message + "\n";
}

// Atomic replace, so a reader never sees half a line. Errors are ignored: the
// display is best effort and must never break the install.
// |now|: the wall clock (host tests pass their simulated one).
inline void Write(const Status& s, const char* path = Path(), time_t now = time(nullptr)) {
  // Recovery and minadbd's fuse server both write it: one temp file each.
  const std::string tmp = std::string(path) + ".tmp" + std::to_string(getpid());
  int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
  if (fd < 0) return;
  const std::string line = Format(s, now);
  bool ok = write(fd, line.data(), line.size()) == static_cast<ssize_t>(line.size());
  close(fd);
  if (!ok || rename(tmp.c_str(), path) != 0) unlink(tmp.c_str());
}

inline void Clear(const char* path = Path()) { unlink(path); }

// Done and Failed stay up for ten minutes so the result is still readable after
// the owner looks back at the phone; Waiting and Receiving until replaced.
inline Status Parse(const std::string& line, time_t now) {
  std::istringstream in(line);
  Status s;
  time_t ts;
  if (!(in >> ts >> s.state >> s.done >> s.total >> s.name) || ts < 0 || ts > now + 5 ||
      s.done < 0 || s.total < 0 || (s.total > 0 && s.done > s.total))
    return {};
  std::getline(in, s.message);
  const size_t b = s.message.find_first_not_of(' ');
  s.message = b == std::string::npos ? "" : s.message.substr(b);
  if (s.state == "Done" || s.state == "Failed") {
    if (now - ts > 600) return {};
  } else if (s.state != "Waiting" && s.state != "Receiving") {
    return {};
  }
  s.updated = ts;
  return s;
}

inline std::string Gib(long long bytes) {
  char buf[32];
  snprintf(buf, sizeof(buf), "%.1f", bytes / 1073741824.0);
  return buf;
}

inline int Percent(const Status& s) {
  return s.total > 0 ? static_cast<int>(s.done * 100 / s.total) : 0;
}

// "46% (2.1 / 4.6 GiB)"
inline std::string ReceiveLine(const Status& s) {
  return std::to_string(Percent(s)) + "% (" + Gib(s.done) + " / " + Gib(s.total) + " GiB)";
}

// An installer line that names why an install stops: "E:...", "E1001: ...",
// or one that says abort / error / failed.
inline bool IsErrorLine(const std::string& line) {
  if (line.size() > 1 && line[0] == 'E' && (line[1] == ':' || (line[1] >= '0' && line[1] <= '9')))
    return true;
  std::string low = line;
  for (char& c : low) c = (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;
  return low.find("abort") != std::string::npos || low.find("error") != std::string::npos ||
         low.find("failed") != std::string::npos;
}

}  // namespace sideload_status
