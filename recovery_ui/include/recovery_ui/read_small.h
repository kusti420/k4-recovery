#pragma once
// A small text file (theme.conf, *.metrics, the theme choice) read whole.
// False when it cannot be opened, a read fails, or it is over |cap| bytes:
// a cut file would parse with keys missing instead of failing.
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

#include <string>

inline bool ReadSmall(const std::string& path, std::string* out, size_t cap = 32768) {
  int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0) return false;
  char buf[4096];
  out->clear();
  bool ok = true;
  for (;;) {
    const ssize_t n = read(fd, buf, sizeof(buf));
    if (n == 0) break;
    if (n < 0) {
      if (errno == EINTR) continue;
      ok = false;
      break;
    }
    out->append(buf, n);
    if (out->size() > cap) {
      ok = false;
      break;
    }
  }
  close(fd);
  if (!ok) out->clear();
  return ok;
}
