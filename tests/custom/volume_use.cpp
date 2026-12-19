// volume_use: a card that automount already mounted is used as it is and left
// mounted; one mounted for the page is unmounted after it.
#include <assert.h>
#include <stdio.h>
#include <unistd.h>
#include "recovery_ui/volume_use.h"

int main() {
  char path[] = "/tmp/volume_use.XXXXXX";
  int fd = mkstemp(path);
  assert(fd >= 0);
  const char text[] = "/dev/block/vold/public:179,1 /storage/ABCD-1234 vfat rw 0 0\n/dev/root / ext4 ro 0 0\n";
  assert(write(fd, text, sizeof(text) - 1) == static_cast<ssize_t>(sizeof(text) - 1));
  close(fd);
  assert(volume_use::MountedAt("/storage/ABCD-1234", path));
  assert(!volume_use::MountedAt("/storage/ABCD", path));
  assert(!volume_use::MountedAt("", path));
  unlink(path);
  int mounts = 0;
  bool owned = true;
  // Automount had it: no second mount (the volume manager answers -EBUSY), not ours to unmount.
  assert(volume_use::Acquire(true, [&] { ++mounts; return false; }, &owned));
  assert(mounts == 0 && !owned);
  assert(volume_use::Acquire(false, [&] { ++mounts; return true; }, &owned));
  assert(mounts == 1 && owned);
  assert(!volume_use::Acquire(false, [&] { return false; }, &owned) && !owned);
  return 0;
}
