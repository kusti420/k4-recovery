#pragma once
#include <dirent.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <openssl/sha.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <ctime>
#include <functional>
#include <string>
#include <vector>

namespace image_backup {
using Digest = std::array<uint8_t, SHA256_DIGEST_LENGTH>;
inline Digest digest(const uint8_t* data, size_t length) {
  Digest sum{};
  SHA256(data, length, sum.data());
  return sum;
}

// Format: SHA256(device:serial:partition) | raw image | SHA256(header + image).
// Staging the entire verified image prevents media changes during restore.
inline bool transfer(int partition, int archive, uint64_t size,
                     const std::string& id, bool restore,
                     const std::function<void(float)>& progress) {
  if (!size || size > 128ULL * 1024 * 1024 || id.empty()) return false;
  const auto key =
      digest(reinterpret_cast<const uint8_t*>(id.data()), id.size());
  const size_t total = size + 2 * key.size();
  struct stat st{};
  if (fstat(archive, &st) != 0 || !S_ISREG(st.st_mode) ||
      st.st_size != static_cast<off_t>(restore ? total : 0))
    return false;
  std::vector<uint8_t> bytes(total);
  auto image = bytes.data() + key.size();
  auto io = [&](int fd, uint8_t* buffer, size_t length, bool writing,
                int phase) {
    size_t offset = 0;
    while (offset < length) {
      auto count = std::min<size_t>(length - offset, 1024 * 1024);
      ssize_t n = writing ? pwrite(fd, buffer + offset, count, offset)
                          : pread(fd, buffer + offset, count, offset);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) return false;
      offset += n;
      progress((phase + float(offset) / length) / 3);
    }
    return true;
  };
  if (restore) {
    if (!io(archive, bytes.data(), total, false, 0) ||
        !std::equal(key.begin(), key.end(), bytes.begin()))
      return false;
  } else {
    std::copy(key.begin(), key.end(), bytes.begin());
    if (!io(partition, image, size, false, 0)) return false;
  }
  auto sum = digest(bytes.data(), size + key.size());
  if (restore) {
    if (!std::equal(sum.begin(), sum.end(), image + size)) return false;
  } else
    std::copy(sum.begin(), sum.end(), image + size);
  int dst = restore ? partition : archive;
  auto data = restore ? image : bytes.data();
  size_t length = restore ? size : total;
  auto expected = digest(data, length);
  if (!io(dst, data, length, true, 1) || fsync(dst) != 0) return false;
  return io(dst, data, length, false, 2) && digest(data, length) == expected;
}
}  // namespace image_backup

#ifndef CUSTOM_BACKUP_HOST
#include <android-base/properties.h>
#include <android-base/unique_fd.h>

#include "recovery_ui/device.h"
#include "recovery_ui/volume_use.h"
#include "volclient.h"

inline void CustomBackup(Device* device, bool restore) {
  using android::base::unique_fd;
  auto ui = device->GetUI();
  auto choose = [&](const std::string& title,
                    const std::vector<std::string>& items) {
    return ui->ShowMenu(
        {title}, items, 0, true,
        std::bind(&Device::HandleMenuKey, device, std::placeholders::_1,
                  std::placeholders::_2));
  };
  auto message = [&](const std::string& text) {
    ui->Print("%s\n", text.c_str());
    choose(text, {"Back"});
  };
  const auto serial = android::base::GetProperty("ro.boot.serialno", "");
  if (android::base::GetProperty("ro.product.device", "") != "a52sxq" ||
      serial.empty() || serial == "unknown") {
    message("Cannot verify A52s identity");
    return;
  }
  std::vector<std::string> parts = {"boot", "recovery"};
  size_t idx =
      choose(restore ? "Restore partition" : "Back up partition", parts);
  if (idx >= parts.size()) return;
  auto manager = android::volmgr::VolumeManager::Instance();
  std::vector<android::volmgr::VolumeInfo> volumes;
  manager->getVolumeInfo(volumes);
  std::vector<std::string> labels;
  std::vector<size_t> ids;
  for (size_t i = 0; i < volumes.size(); i++) {
    auto& v = volumes[i];
    if (v.mMountable && v.mId.rfind("public:", 0) == 0) {
      labels.push_back(v.mLabel + " " + v.mId);
      ids.push_back(i);
    }
  }
  if (ids.empty()) {
    message("Insert microSD or USB storage");
    return;
  }
  size_t selected = choose("External storage", labels);
  if (selected >= ids.size()) return;
  auto& vol = volumes[ids[selected]];
  bool owned = false;  // automount may hold it already: then leave it mounted
  if (!volume_use::Acquire(volume_use::MountedAt(vol.mPath), [&] { return manager->volumeMount(vol.mId); }, &owned)) {
    message("Mount failed");
    return;
  }
  auto run = [&]() -> std::string {
    const auto& part = parts[idx];
    std::string prefix = "a52sxq-" + part + "-";
    std::string name = prefix + std::to_string(time(nullptr)) + ".bak";
    unique_fd dir(open(vol.mPath.c_str(),
                       O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (dir.get() < 0) return "External storage unavailable";
    if (restore) {
      auto* list = opendir(vol.mPath.c_str());
      if (!list) return "Cannot list backups";
      std::vector<std::string> names;
      while (auto* entry = readdir(list)) {
        std::string file = entry->d_name;
        if (file.rfind(prefix, 0) == 0 && file.size() > prefix.size() + 4 &&
            file.substr(file.size() - 4) == ".bak" &&
            file.find_first_not_of("0123456789", prefix.size()) ==
                file.size() - 4)
          names.push_back(file);
      }
      closedir(list);
      if (names.empty()) return "No matching partition backups";
      std::sort(names.rbegin(), names.rend());
      size_t chosen = choose("Choose image", names);
      if (chosen >= names.size()) return "";
      name = names[chosen];
      if (choose("Overwrite " + part + " with " + name + "?",
                 {"Cancel", "Restore"}) != 1)
        return "";
    }
    std::string block = "/dev/block/bootdevice/by-name/" + part;
    unique_fd disk(
        open(block.c_str(), O_CLOEXEC | (restore ? O_RDWR : O_RDONLY)));
    struct stat st{};
    uint64_t size = 0;
    if (disk.get() < 0 || fstat(disk.get(), &st) != 0 || !S_ISBLK(st.st_mode) ||
        ioctl(disk.get(), BLKGETSIZE64, &size) != 0)
      return "Cannot open partition";
    unique_fd archive(
        openat(dir.get(), name.c_str(),
               O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK |
                   (restore ? O_RDONLY : O_RDWR | O_CREAT | O_EXCL),
               0600));
    if (archive.get() < 0) return "Cannot open backup file";
    ui->SetEnableReboot(false);
    ui->BeginOperation(RecoveryUI::OperationKind::kTask, part);
    ui->SetProgressType(RecoveryUI::DETERMINATE);
    ui->ShowProgress(1, 0);
    bool ok = image_backup::transfer(
        disk.get(), archive.get(), size, "a52sxq:" + serial + ":" + part,
        restore, [&](float value) { ui->SetProgress(value); });
    ui->EndOperation(ok, ok ? (restore ? "Restored" : "Backed up") : (restore ? "Restore failed" : "Backup failed"));
    ui->SetProgressType(RecoveryUI::EMPTY);
    ui->SetEnableReboot(true);
    archive.reset();
    if (!ok && !restore) unlinkat(dir.get(), name.c_str(), 0);
    if (!ok)
      return restore ? "Restore failed. Check image before reboot."
                     : "Backup failed";
    return restore ? "Restored and verified " + part : "Verified " + name;
  };
  auto result = run();
  if (owned && !manager->volumeUnmount(vol.mId)) result += " Unmount failed.";
  if (!result.empty()) message(result);
}
#endif
