// The updater sees a real exec, inherited status pipe and two separate tmpfs
// mounts. A regular file stands in for FUSE's package.zip, not a FUSE server.
#include "../../install/installer_tmp.h"
#include <sys/wait.h>

#include <cassert>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace android::base {
bool StartsWith(const std::string& path, const char* prefix) { return path.find(prefix) == 0; }
}
#define CHECK assert
#define LOG(level) std::cerr
static int ensure_path_mounted(const std::string&) { return 0; }
static bool CheckPathCanonical(const std::string&) { return true; }
#include "route.inc"

static bool Commands(const std::string& package, int status_fd, int retry_count,
                     std::vector<std::string>* cmd) {
  constexpr int kRecoveryApiVersion = 3;
  const std::string binary_path = "/tmp/update-binary";
#include "args.inc"
}

static bool Run(const std::string& path, bool retry, const std::string& payload) {
  assert(std::ofstream(path) << payload);
  install_tmp::KernelLock lock;
  assert(lock.Acquire());
  int fd[2];
  assert(pipe(fd) == 0);
  std::vector<std::string> args;
  assert(Commands(path, fd[1], retry, &args));
#include "rewrite.inc"
  pid_t pid = fork();
  assert(pid >= 0);
  if (!pid) {
    close(fd[0]);
    assert(install_tmp::Mount(1024));
    std::vector<char*> argv;
    for (auto& s : args) argv.push_back(s.data());
    argv.push_back(nullptr);
    execv(argv[0], argv.data());
    perror("execv");
    _exit(1);
  }
  close(fd[1]);
  char data[256];
  ssize_t n = read(fd[0], data, sizeof(data));
  close(fd[0]);
  int status;
  assert(waitpid(pid, &status, 0) == pid);
  return WIFEXITED(status) && WEXITSTATUS(status) == 0 && n > 0 &&
         std::string(data, n) == "ui_print " + payload + (retry ? " retry\n" : "\n");
}

int main(int argc, char** argv) {
  if (argc != 2) {
    assert(argc == 4 || argc == 5);
    std::string payload;
    std::getline(std::ifstream(argv[3]), payload);
    if (payload.empty() || access("/tmp/.shared/a52s-k612.lock/pid", R_OK)) return 1;
    std::ofstream out(std::string("/proc/self/fd/") + argv[2]);
    out << "ui_print " << payload << (argc == 5 ? " " + std::string(argv[4]) : "") << std::endl;
    return out.good() ? 0 : 1;
  }
  assert(chroot(argv[1]) == 0 && chdir("/") == 0);
  const std::string fuse = FUSE_SIDELOAD_HOST_PATHNAME;
  const std::string cache = "/cache/kernel 6.12.zip", tmp = "/tmp/kernel.zip";
  int failures = 0, checks = 0;
  auto exercise = [&](const std::string& path, bool retry, const std::string& payload) {
    ++checks;
    if (!Run(path, retry, payload)) {
      std::cerr << "FAIL " << payload << " via " << path << " retry=" << retry << "\n";
      ++failures;
    }
  };
  // Replace the FUSE fixture each time, like a queue advancing to the next ZIP.
  for (const char* route : {"internal", "external SD", "adb sideload", "queue 1", "queue 2"})
    exercise(fuse, false, route);
  for (const auto& source : {cache, tmp, std::string("/data/media/0/kernel.zip")}) {
    bool via_fuse = false;
    assert(SetupPackageMount(source, &via_fuse));
    assert(via_fuse == (source != cache));
    exercise(via_fuse ? fuse : source, false, source);
    if (!via_fuse) exercise(source, true, source);
  }
  // Also exercise direct /tmp input to the non-A/B builder.
  exercise(tmp, false, tmp);
  std::cerr << "kernel source, exec and status pipe: " << failures << " failures / " << checks << "\n";
  return failures != 0;
}
