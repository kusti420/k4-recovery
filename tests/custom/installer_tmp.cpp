#include <initializer_list>
#include <cassert>
#include <cstdio>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>
#if __has_include("../../install/installer_tmp.h")
#include "../../install/installer_tmp.h"
#endif
static long Free() {
  struct statvfs s {};
  assert(statvfs("/tmp", &s) == 0);
  return s.f_bavail * s.f_frsize / 1024;
}
int main() {
  assert(Free() <= 256 * 1024);
  assert(fclose(fopen("/tmp/update-binary", "w")) == 0);
  for (int result : {0, 1}) {
#ifdef K4_TMP_TEST
    install_tmp::KernelLock lock, other;
    assert(lock.Acquire() && !other.Acquire());
#endif
    pid_t pid = fork();
    assert(pid >= 0);
    if (!pid) {
#ifdef K4_TMP_TEST
      assert(install_tmp::Budget(0) == 0);
      assert(install_tmp::Budget(1536 * 1024) == 0);
      assert(install_tmp::Budget(2048 * 1024) == 512);
      if (!install_tmp::Mount(install_tmp::Budget(4 * 1024 * 1024))) { perror("mount scratch"); _exit(3); }
#endif
      fprintf(stderr, "kernel needs 678180 KiB, updater has %ld KiB\n", Free());
      if (Free() < 678180) _exit(2);
      assert(Free() <= 1024 * 1024);
      struct statvfs shared {};
      assert(statvfs("/tmp/.shared", &shared) == 0);
      assert(shared.f_blocks * shared.f_frsize <= 256 * 1024 * 1024);
      assert(access("/tmp/.shared/a52s-k612.lock/pid", R_OK) == 0);
      assert(access("/tmp/a52s-k612.lock", F_OK) != 0);
      assert(access("/tmp/.shared/update-binary", R_OK) == 0);
      assert(fclose(fopen("/tmp/work", "w")) == 0);
      assert(fclose(fopen("/tmp/a52s-k612.log", "w")) == 0);
      _exit(result);
    }
    int status;
    assert(waitpid(pid, &status, 0) == pid);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != result) return 1;
    assert(access("/tmp/work", F_OK) != 0 && access("/tmp/a52s-k612.log", F_OK) == 0);
    assert(Free() <= 256 * 1024);
  }
}
