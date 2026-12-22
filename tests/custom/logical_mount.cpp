// Vendor/product/odm in super mount read-only even when the fstab names only
// ext4 and the image is erofs (One UI 9 on the A52s).
#include "../../recovery_ui/include/recovery_ui/logical_mount.h"
#include <cassert>
int main() {
  assert(LogicalDevicePath("vendor") == "/dev/block/mapper/vendor");
  assert(LogicalDevicePath("/dev/block/mapper/odm") == "/dev/block/mapper/odm");
  // fstab says ext4 only; nothing detected: erofs must still be tried.
  auto types = LogicalMountTypes("", { "ext4" });
  assert((types == std::vector<std::string>{ "ext4", "erofs", "f2fs" }));
  // Detected type goes first, no repeats, emmc never.
  types = LogicalMountTypes("erofs", { "ext4", "erofs", "emmc" });
  assert((types == std::vector<std::string>{ "erofs", "ext4", "f2fs" }));
  // A kernel that only accepts erofs on this node: mounted as erofs.
  std::vector<std::string> tried;
  auto only_erofs = [&](const std::string& dev, const std::string& mp, const std::string& t) {
    assert(dev == "/dev/block/mapper/odm" && mp == "/mnt/odm");
    tried.push_back(t);
    return t == "erofs";
  };
  assert(MountLogicalReadOnly(LogicalDevicePath("odm"), "/mnt/odm", LogicalMountTypes("", { "ext4" }), only_erofs) == "erofs");
  assert((tried == std::vector<std::string>{ "ext4", "erofs" }));
  // Nothing mounts: empty result.
  assert(MountLogicalReadOnly("/x", "/y", { "ext4" }, [](auto&, auto&, auto&) { return false; }).empty());
}
