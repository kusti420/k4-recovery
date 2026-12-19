// Read-only mount of a logical (super) partition whatever its file system.
// The device fstab lists only ext4 for vendor/product/odm, but One UI 9 ships
// them as erofs, so fs_mgr's EnsurePathMounted tries ext4 alone and fails.
// This tries the detected type first, then the fstab types, then the usual
// read-only types, on /dev/block/mapper/<name>.
#pragma once
#include <functional>
#include <string>
#include <vector>

// Device node of a logical fstab entry ("vendor" -> /dev/block/mapper/vendor).
inline std::string LogicalDevicePath(const std::string& blk_device) {
  if (!blk_device.empty() && blk_device[0] == '/') return blk_device;
  return "/dev/block/mapper/" + blk_device;
}

// File system types to try, in order, without repeats.
inline std::vector<std::string> LogicalMountTypes(const std::string& detected,
                                                  const std::vector<std::string>& fstab_types) {
  std::vector<std::string> out;
  auto add = [&](const std::string& t) {
    if (t.empty() || t == "emmc" || t == "swap") return;
    for (const auto& o : out) if (o == t) return;
    out.push_back(t);
  };
  add(detected);
  for (const auto& t : fstab_types) add(t);
  for (const char* t : { "erofs", "ext4", "f2fs" }) add(t);
  return out;
}

// |mount_fn(device, mount_point, type)| returns true on success; returns the
// type that mounted, or "" when none did.
inline std::string MountLogicalReadOnly(
    const std::string& device, const std::string& mount_point, const std::vector<std::string>& types,
    const std::function<bool(const std::string&, const std::string&, const std::string&)>& mount_fn) {
  for (const auto& t : types)
    if (mount_fn(device, mount_point, t)) return t;
  return "";
}
