// The Mount page never shows "Success" or another stale errno for a failure.
#include "../../recovery_ui/include/recovery_ui/mount_status.h"
#include <cassert>
#include <cerrno>
int main() {
  assert(MountStatusText(true, false, "/cache", 0) == "Mounted /cache");
  assert(MountStatusText(true, true, "/cache", 0) == "Unmounted /cache");
  // Failure from a helper that sets no errno.
  const std::string helper = MountStatusText(false, false, "/data", 0);
  assert(helper == "Could not mount /data: see the log");
  assert(helper.find("Success") == std::string::npos);
  // Failure of a direct umount() keeps its real error.
  assert(MountStatusText(false, true, "/efs", EBUSY) ==
         "Could not unmount /efs: " + std::string(strerror(EBUSY)));
}
