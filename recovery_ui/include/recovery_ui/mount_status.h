#pragma once
// Status line of the Mount page. |err| is errno from a direct mount()/umount()
// call, 0 otherwise: ensure_path_mounted and VolumeManager do not set errno
// reliably, so their failures point at the log instead of a stale error.
#include <cstring>
#include <string>

inline std::string MountStatusText(bool ok, bool was_mounted, const std::string& mount_point,
                                   int err) {
  std::string s = ok ? (was_mounted ? "Unmounted " : "Mounted ")
                     : (was_mounted ? "Could not unmount " : "Could not mount ");
  s += mount_point;
  if (!ok) s += err ? ": " + std::string(strerror(err)) : ": see the log";
  return s;
}
