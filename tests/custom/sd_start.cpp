// Exercise InstallWithFuseFromPath without a provider, signal, process, or device.
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cerrno>
#include <functional>
#include <iostream>
#include <memory>
#include <string_view>
#include <cstdlib>

enum InstallResult { INSTALL_SUCCESS, INSTALL_ERROR };
struct RecoveryUI { void SetProgress(float) {} };
struct Device { RecoveryUI ui; RecoveryUI* GetUI() { return &ui; } };
struct Package {
  static auto CreateFilePackage(const char*, std::function<void(float)>) { return std::make_unique<Package>(); }
};
static constexpr char FUSE_SIDELOAD_HOST_PATHNAME[] = "package";
static constexpr char FUSE_SIDELOAD_HOST_EXIT_PATHNAME[] = "exit";
static constexpr pid_t provider = 713;
enum Scenario { NoChild, EarlyExit, Interrupted, LostChild, Late, Timeout, InterruptedStat,
                InterruptedExit, InterruptedReap, LostAfter, Failed, Normal };
struct State {
  Scenario scenario;
  int polls, stats, exits, reaps, installs, signals, sleeps, invalid;
};
static State s{};
static pid_t MockFork() { if (s.scenario == NoChild) { errno = EAGAIN; return -1; } return provider; }
static int Error(int code) { errno = code; return -1; }
static pid_t MockWait(pid_t pid, int* status, int flags) {
  if (pid != provider) ++s.invalid;
  // Always initialize even for the old implementation's failed waits.
  *status = 0;
  if (flags == WNOHANG) {
    ++s.polls;
    if (s.scenario == EarlyExit) { *status = 1 << 8; return provider; }
    if (s.scenario == Interrupted && s.polls == 1) return Error(EINTR);
    if (s.scenario == LostChild) return Error(ECHILD);
    return 0;
  }
  ++s.reaps;
  if (s.scenario == InterruptedReap && s.reaps == 1) return Error(EINTR);
  if (s.scenario == LostAfter) return Error(ECHILD);
  if (s.signals) *status = SIGKILL;
  return provider;
}
static int MockStat(const char* path, struct stat*) {
  if (path == FUSE_SIDELOAD_HOST_EXIT_PATHNAME) {
    ++s.exits;
    if (s.scenario == InterruptedExit && s.exits == 1) return Error(EINTR);
    return 0;
  }
  ++s.stats;
  if (s.scenario == InterruptedStat && s.stats == 1) return Error(EINTR);
  if (s.scenario == Timeout || s.scenario == NoChild || (s.scenario == Late && s.stats < 3))
    return Error(ENOENT);
  return 0;
}
static int MockSignal(pid_t pid, int sig) {
  if (pid != provider || sig != SIGKILL) ++s.invalid;
  ++s.signals;
  return 0;
}
static InstallResult InstallPackage(Package*, std::string_view, bool, int, Device*) {
  ++s.installs;
  return s.scenario == Failed ? INSTALL_ERROR : INSTALL_SUCCESS;
}
struct NullLog { template<class T> NullLog& operator<<(T) { return *this; } };
#define PLOG(x) NullLog{}
#define LOG(x) NullLog{}
#define fork() MockFork()
#define waitpid(...) MockWait(__VA_ARGS__)
#define kill(...) MockSignal(__VA_ARGS__)
#define sleep(...) (++s.sleeps)
#define stat(...) MockStat(__VA_ARGS__)
#define StartInstallPackageFuse(...) false
#define _exit(code) ((void)(code), std::abort())
#include "sd_start.inc"
int main() {
  Device device;
  int failures = 0;
  for (auto scene : {NoChild, EarlyExit, Interrupted, LostChild, Late, Timeout, InterruptedStat,
                     InterruptedExit, InterruptedReap, LostAfter, Failed, Normal}) {
    s = {};
    s.scenario = scene;
    auto result = InstallWithFuseFromPath("/media/zip", &device);
    const bool early = scene == NoChild || scene == EarlyExit || scene == LostChild;
    const bool run = !early && scene != Timeout;
    bool ok = !s.invalid && s.installs == int(run) && s.signals == int(scene == Timeout) &&
              s.sleeps == (scene == Late ? 2 : scene == Timeout ? SDCARD_INSTALL_TIMEOUT - 1 : 0) &&
              s.reaps == int(!early) + int(scene == InterruptedReap) &&
              (scene != NoChild || s.polls == 0) && (!early || (!s.stats && !s.exits)) &&
              (!run || s.exits == 1 + int(scene == InterruptedExit)) &&
              result == (run && scene != Failed ? INSTALL_SUCCESS : INSTALL_ERROR);
    if (!ok) {
      ++failures;
      std::cerr << "FAIL case " << scene << " polls " << s.polls << " stats " << s.stats
                << " installs " << s.installs << " signal calls " << s.signals << " invalid PID "
                << s.invalid << " reap " << s.reaps << " exit stats " << s.exits << "\n";
    }
  }
  std::cout << "SD provider lifecycle: " << failures << " failures / 12 simulated paths\n";
  return failures != 0;
}
