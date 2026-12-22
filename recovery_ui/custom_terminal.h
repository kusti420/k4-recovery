#pragma once
// Terminal: type a command with the menu-row keyboard (or pick a common one),
// run it as root with sh, and read the output in the log viewer.
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <string>
#include <vector>

#include "recovery_ui/command_unlock.h"

namespace terminal {
struct Result {
  std::string output;
  int status = -1;  // exit code, or -1 when killed
  bool timed_out = false, truncated = false;
};
inline const char* Shell() { return access("/system/bin/sh", X_OK) == 0 ? "/system/bin/sh" : "/bin/sh"; }

// stdout and stderr together; no stdin; killed after timeout_ms.
inline Result Run(const std::string& command, int timeout_ms = 30000, size_t limit = 256 * 1024) {
  Result r;
  int fds[2];
  if (pipe2(fds, O_CLOEXEC) != 0) return r;
  pid_t pid = fork();
  if (pid < 0) {
    close(fds[0]);
    close(fds[1]);
    return r;
  }
  if (pid == 0) {
    setpgid(0, 0);
    int null = open("/dev/null", O_RDONLY);
    dup2(null, 0);
    dup2(fds[1], 1);
    dup2(fds[1], 2);
    execl(Shell(), "sh", "-c", command.c_str(), nullptr);
    _exit(127);
  }
  close(fds[1]);
  struct timespec start{}, now{};
  clock_gettime(CLOCK_MONOTONIC, &start);
  char buf[4096];
  for (;;) {
    clock_gettime(CLOCK_MONOTONIC, &now);
    long left = timeout_ms - ((now.tv_sec - start.tv_sec) * 1000 + (now.tv_nsec - start.tv_nsec) / 1000000);
    if (left <= 0) {
      r.timed_out = true;
      break;
    }
    struct pollfd p{fds[0], POLLIN, 0};
    int n = poll(&p, 1, int(left));
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) continue;
    ssize_t got = read(fds[0], buf, sizeof(buf));
    if (got < 0 && errno == EINTR) continue;
    if (got <= 0) break;
    if (r.output.size() < limit) r.output.append(buf, std::min<size_t>(got, limit - r.output.size()));
    else r.truncated = true;
  }
  close(fds[0]);
  if (r.timed_out) kill(-pid, SIGKILL);
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  r.status = WIFEXITED(status) && !r.timed_out ? WEXITSTATUS(status) : -1;
  return r;
}
inline const std::vector<std::string>& Presets() {
  static const std::vector<std::string> list = {
      "df -h", "mount", "ls -la " + command_unlock::InternalStorage(), "getprop | grep -E 'build|boot'",
      "dmesg | tail -n 60", "logcat -d -t 60", "ls -l /dev/block/bootdevice/by-name",
  };
  return list;
}
}  // namespace terminal

#ifndef CUSTOM_TERMINAL_HOST_TEST
#include "recovery_ui/custom_keyboard.h"
#include "recovery_ui/device.h"

namespace terminal {
inline void TerminalPage(Device* device) {
  auto ui = device->GetUI();
  auto choose = [&](const std::vector<std::string>& h, const std::vector<std::string>& items,
                    size_t initial) {
    return ui->ShowMenu(h, items, initial, true, [device](int key, bool visible) {
      return device->HandleMenuKey(key, visible);
    });
  };
  std::string command, last;
  for (;;) {
    std::vector<std::string> items{"Close", "Type a command"};
    if (!last.empty()) items.push_back("Again: " + last);
    size_t presets = items.size();
    for (auto& p : Presets()) items.push_back(p);
    size_t c = choose({"Terminal", "Root shell. Output opens in the log viewer."}, items, 1);
    if (c == 0 || c >= items.size()) return;
    if (c == 1) {
      command = last;
      if (!custom_keyboard::Edit(choose, "Command", &command) || command.empty()) continue;
    } else {
      command = c < presets ? last : Presets()[c - presets];
    }
    last = command;
    ui->Print("# %s\n", command.c_str());
    auto r = Run(command);
    std::string text = "# " + command + "\n" + r.output;
    if (r.truncated) text += "\n[output cut at 256 KB]";
    text += r.timed_out ? "\n[stopped after 30 s]\n" : "\n[exit " + std::to_string(r.status) + "]\n";
    const char* path = "/tmp/terminal.txt";
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd >= 0) {
      ssize_t ignored = write(fd, text.data(), text.size());
      (void)ignored;
      close(fd);
      ui->ShowFile(path);
    }
  }
}
}  // namespace terminal
#endif
