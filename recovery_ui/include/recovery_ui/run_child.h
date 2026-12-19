#pragma once
// Runs |path| |arg| with |input| on its stdin and calls |line| for every line
// it prints (stdout and stderr). Returns the exit code, -1 when it could not
// run or was killed. Used by data_decrypt.cpp for datadecrypt.
//
// The input is written into the pipe before the fork: a child that dies before
// reading (a missing binary or library) can then never raise SIGPIPE in
// recovery, which does not ignore it. The pipes are close-on-exec so children
// forked by other threads at the same time do not keep them open (a held write
// end means no EOF, and the reader would wait for that other child).
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <functional>
#include <string>

namespace run_child {

// Bigger input would block the write before the fork (pipe capacity).
constexpr size_t kMaxInput = 4096;

inline int Run(const char* path, const char* arg, const char* ld_path, const std::string& input,
               const std::function<void(const std::string&)>& line) {
  if (input.size() > kMaxInput) return -1;
  int out[2], in[2];
  if (pipe2(out, O_CLOEXEC) != 0) return -1;
  if (pipe2(in, O_CLOEXEC) != 0) {
    close(out[0]);
    close(out[1]);
    return -1;
  }
  size_t done = 0;
  while (done < input.size()) {
    const ssize_t n = write(in[1], input.data() + done, input.size() - done);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) break;
    done += n;
  }
  close(in[1]);
  if (done != input.size()) {
    close(in[0]);
    close(out[0]);
    close(out[1]);
    return -1;
  }
  const pid_t pid = fork();
  if (pid == 0) {
    // dup2 clears close-on-exec on the new descriptors.
    dup2(in[0], STDIN_FILENO);
    dup2(out[1], STDOUT_FILENO);
    dup2(out[1], STDERR_FILENO);
    if (ld_path) setenv("LD_LIBRARY_PATH", ld_path, 1);
    execl(path, path, arg, nullptr);
    _exit(127);
  }
  close(in[0]);
  close(out[1]);
  if (pid < 0) {
    close(out[0]);
    return -1;
  }
  if (FILE* f = fdopen(out[0], "re")) {
    char buf[512];
    while (fgets(buf, sizeof(buf), f)) {
      std::string s = buf;
      while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
      line(s);
    }
    fclose(f);
  } else {
    close(out[0]);
  }
  int status = 0;
  while (waitpid(pid, &status, 0) < 0) {
    if (errno != EINTR) return -1;
  }
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

}  // namespace run_child
