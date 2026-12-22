#pragma once
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace lab_ui {
constexpr char kRequest[] = "/tmp/ui.req";
constexpr char kReply[] = "/tmp/ui.json";
inline bool Pending(const char* request = kRequest) {
#ifdef K4_LAB_UI
  struct stat st {};
  return lstat(request, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == geteuid();
#else
  (void)request;
  return false;
#endif
}

// Never expose a partial menu to the reader.
template <class Snapshot>
bool Serve(const char* request, const char* reply, Snapshot snapshot) {
  if (!Pending(request)) return false;
  std::string tmp = std::string(reply) + ".XXXXXX";
  const int fd = mkstemp(tmp.data());
  if (fd < 0) return false;
  const auto json = snapshot();
  size_t sent = 0;
  while (sent < json.size()) {
    const auto n = write(fd, json.data() + sent, json.size() - sent);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) break;
    sent += n;
  }
  if (close(fd) == 0 && sent == json.size() && rename(tmp.c_str(), reply) == 0) return unlink(request) == 0;
  unlink(tmp.c_str());
  return false;
}
}  // namespace lab_ui
