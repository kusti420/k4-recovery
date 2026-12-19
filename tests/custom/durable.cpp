// Settings (and the theme choice, same helper) are written so that a cut
// power leaves the old or the new file: data fsynced before the rename, the
// directory fsynced after it. fsync and rename are interposed to see the order.
#include "../../recovery_ui/include/recovery_ui/custom_settings.h"
#include <fcntl.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <cassert>
#include <climits>
#include <cstring>
#include <string>
#include <vector>

static std::vector<std::string> g_calls;
static std::string PathOf(int fd) {
  char link[64], buf[PATH_MAX];
  snprintf(link, sizeof(link), "/proc/self/fd/%d", fd);
  ssize_t n = readlink(link, buf, sizeof(buf) - 1);
  return n > 0 ? std::string(buf, n) : "?";
}
extern "C" int fsync(int fd) {
  g_calls.push_back("fsync " + PathOf(fd));
  return static_cast<int>(syscall(SYS_fsync, fd));
}
extern "C" int rename(const char* from, const char* to) {
  g_calls.push_back(std::string("rename ") + from + " " + to);
  return static_cast<int>(syscall(SYS_renameat, AT_FDCWD, from, AT_FDCWD, to));
}

int main() {
  char tmpl[] = "/tmp/durable.XXXXXX";
  const std::string dir = mkdtemp(tmpl);
  char real[PATH_MAX];
  assert(realpath(dir.c_str(), real));
  const std::string rdir = real, file = rdir + "/settings";
  custom_settings::Settings s;
  assert(custom_settings::Save(s, file));
  const std::vector<std::string> want = {"fsync " + file + ".tmp",
                                         "rename " + file + ".tmp " + file, "fsync " + rdir};
  for (auto& c : g_calls) fprintf(stderr, "  %s\n", c.c_str());
  assert(g_calls == want);
  assert(custom_settings::Load(file).adb == s.adb);
  assert(access((file + ".tmp").c_str(), F_OK) != 0);
  g_calls.clear();
  assert(custom_settings::WriteDurably(rdir + "/theme", "retro-crt\n"));
  assert(g_calls.size() == 3 && g_calls[2] == "fsync " + rdir);
  // An unwritable place fails cleanly.
  assert(!custom_settings::WriteDurably(rdir + "/no/such/theme", "x"));
  unlink(file.c_str());
  unlink((rdir + "/theme").c_str());
  rmdir(rdir.c_str());
}
