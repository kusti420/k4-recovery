#pragma once

#include <fcntl.h>
#include <sched.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>

namespace install_tmp {
// Leave 1.5 GiB for recovery, future adb writes, capture and updater processes.
// Size is a ceiling. tmpfs allocates pages only as the updater writes them.
inline unsigned Budget(unsigned long long available_kb) {
  const auto mib = available_kb / 1024;
  if (mib <= 1536) return 0;
  return mib >= 2560 ? 1024 : static_cast<unsigned>(mib - 1536);
}

inline unsigned AvailableBudget() {
  FILE* in = fopen("/proc/meminfo", "re");
  if (!in) return 0;
  char line[256];
  unsigned long long kb = 0;
  while (fgets(line, sizeof(line), in)) {
    if (sscanf(line, "MemAvailable: %llu kB", &kb) == 1) break;
  }
  fclose(in);
  return Budget(kb);
}

// The updater uses a mkdir/pid lock. Keep it visible to a second copy
// launched from the recovery shell while our updater has a private /tmp.
class KernelLock {
 public:
  KernelLock() = default;
  KernelLock(const KernelLock&) = delete;
  KernelLock& operator=(const KernelLock&) = delete;
  bool Acquire() {
    if (mkdir(dir, 0700) != 0) return false;
    held = true;
    FILE* out = fopen(pid, "wex");
    if (!out) return false;
    const bool ok = fprintf(out, "%d\n", getpid()) > 0;
    return fclose(out) == 0 && ok;
  }
  ~KernelLock() {
    if (held) {
      unlink(pid);
      rmdir(dir);
    }
  }

 private:
  static constexpr auto dir = "/tmp/a52s-k612.lock";
  static constexpr auto pid = "/tmp/a52s-k612.lock/pid";
  bool held = false;
};

// Called only in the kernel updater child. Remounting the existing tmpfs
// would also increase the adb limit, even inside a new mount namespace.
inline bool Mount(unsigned mib) {
  if (mib <= 256 || mib > 1024) return false;
  if (unshare(CLONE_NEWNS) != 0 || mount(nullptr, "/", nullptr, MS_PRIVATE | MS_REC, nullptr) != 0) return false;
  const int old = open("/tmp", O_DIRECTORY | O_RDONLY | O_CLOEXEC);
  if (old < 0) return false;
  char source[64], options[64];
  snprintf(source, sizeof(source), "/proc/self/fd/%d", old);
  snprintf(options, sizeof(options), "size=%um,mode=0755", mib);
  const bool ok = mount("tmpfs", "/tmp", "tmpfs", MS_NOSUID | MS_NODEV, options) == 0 &&
                  mkdir("/tmp/.shared", 0700) == 0 &&
                  mount(source, "/tmp/.shared", nullptr, MS_BIND, nullptr) == 0 &&
                  symlink(".shared/a52s-k612.log", "/tmp/a52s-k612.log") == 0;
  close(old);
  return ok;
}
}  // namespace install_tmp
