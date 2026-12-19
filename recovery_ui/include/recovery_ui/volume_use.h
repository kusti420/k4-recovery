#pragma once
// A page that needs a removable volume (backup, restore, install queue) mounts
// it only when it is not mounted yet, and unmounts only what it mounted.
// Automount (Settings > Mount at start) keeps the card mounted: the volume
// manager refuses a second mount (-EBUSY, "Mount failed"), and unmounting it
// afterwards would take it away from the Mount page and Files.
#include <fstream>
#include <sstream>
#include <string>

namespace volume_use {

inline bool MountedAt(const std::string& mount_point, const char* mounts = "/proc/self/mounts") {
  if (mount_point.empty()) return false;
  std::ifstream in(mounts);
  std::string line;
  while (std::getline(in, line)) {
    std::istringstream fields(line);
    std::string dev, mp;
    if (fields >> dev >> mp && mp == mount_point) return true;
  }
  return false;
}

// Makes the volume available. *owned: this call mounted it, so the caller
// unmounts it when done. Returns false when it could not be mounted.
template <class MountFn>
bool Acquire(bool already_mounted, MountFn mount, bool* owned) {
  *owned = false;
  if (already_mounted) return true;
  if (!mount()) return false;
  *owned = true;
  return true;
}

}  // namespace volume_use
