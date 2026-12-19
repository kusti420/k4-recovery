// run_child::Run (datadecrypt runner): a child that dies before reading its
// stdin must not kill the caller with SIGPIPE; output lines arrive; no fd leaks.
#include <assert.h>
#include <dirent.h>
#include <signal.h>
#include <stdio.h>
#include <vector>
#include "recovery_ui/run_child.h"

static int OpenFds() {
  int n = 0;
  DIR* d = opendir("/proc/self/fd");
  while (readdir(d)) ++n;
  closedir(d);
  return n;
}

int main() {
  signal(SIGPIPE, SIG_DFL);  // as in recovery
  const int fds = OpenFds();
  // A credential sent to a binary that cannot start (missing file or library).
  for (int i = 0; i < 300; ++i) {
    const int rc = run_child::Run("/nonexistent/datadecrypt", "--unlock", "/kmlib", "1234\n", [](const std::string&) {});
    if (rc != 127) { fprintf(stderr, "missing binary: exit %d, expected 127\n", rc); return 1; }
  }
  std::vector<std::string> lines;
  int rc = run_child::Run("/bin/cat", "-", nullptr, "step: one\nerror: two\r\n", [&](const std::string& s) { lines.push_back(s); });
  assert(rc == 0);
  assert((lines == std::vector<std::string>{"step: one", "error: two"}));
  // A child that exits without reading while the caller still writes: the old
  // runner wrote after the fork and died of SIGPIPE here.
  rc = run_child::Run("/bin/true", "", nullptr, std::string(100000, 'x'), [](const std::string&) {});
  assert(rc == -1);
  if (OpenFds() != fds) { fprintf(stderr, "fd leak: %d open before, %d after\n", fds, OpenFds()); return 1; }
  return 0;
}
