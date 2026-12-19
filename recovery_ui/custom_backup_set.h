#pragma once
// Backup sets: several partitions into one named folder with a manifest of
// SHA-256 per image. Restore verifies every chosen image before it writes any.
#include <fcntl.h>
#include <openssl/sha.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace backup_set {
constexpr uint64_t kMiB = 1024 * 1024;
// Restores are staged whole in RAM so the source cannot change between the
// check and the write; larger images (super) are backup only.
constexpr uint64_t kRestoreLimit = 128 * kMiB;
constexpr uint64_t kAdbLimit = 512 * kMiB;
constexpr const char* kManifest = "manifest.sha256";

struct Part {
  const char* name;
  bool default_on;
};
inline const std::vector<Part>& Parts() {
  static const std::vector<Part> parts = {
      {"boot", true},   {"recovery", true}, {"dtbo", true},
      {"vendor_boot", true}, {"efs", true}, {"sec_efs", false},
      {"super", false},
  };
  return parts;
}

// Identity and radio data: never written without a second, separate yes.
inline bool NeedsSecondConfirm(const std::string& part) {
  static const char* list[] = {"efs",   "sec_efs", "modem", "modemst1",
                               "modemst2", "fsg",  "fsc",   "persist"};
  for (auto* p : list)
    if (part == p) return true;
  return false;
}

inline std::string Sanitize(const std::string& in) {
  std::string out;
  for (char c : in) {
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
    if (out.size() < 40) out += ok ? c : '-';
  }
  while (!out.empty() && (out[0] == '.' || out[0] == '-')) out.erase(0, 1);
  return out.empty() ? "unknown" : out;
}

// 2026-12-19_1030_<version>, with _2, _3 on a same-minute collision.
inline std::string FolderName(time_t when, const std::string& version,
                              const std::function<bool(const std::string&)>& exists) {
  struct tm t{};
  localtime_r(&when, &t);
  char stamp[32];
  strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H%M", &t);
  std::string base = std::string(stamp) + "_" + Sanitize(version);
  std::string name = base;
  for (int i = 2; exists(name) && i < 100; i++) name = base + "_" + std::to_string(i);
  return name;
}

// Value of key=value in a build.prop text.
inline std::string PropValue(const std::string& text, const std::string& key) {
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line))
    if (line.rfind(key + "=", 0) == 0) return line.substr(key.size() + 1);
  return {};
}

// Files on internal storage must belong to media_rw (1023) with group access,
// or Android and a PC cannot read them after boot. -1 keeps root ownership.
struct Owner {
  int uid = -1, gid = -1;
  mode_t dir = 0700, file = 0600;
};
inline Owner OwnerFor(const std::string& root) {
  if (root == "/data/media" || root.rfind("/data/media/", 0) == 0) return {1023, 1023, 0770, 0660};
  return {};
}

// Room for every image plus 5% and 64 MiB for the filesystem's own needs.
inline bool FitsFree(uint64_t need, uint64_t free_bytes) {
  return free_bytes >= need + need / 20 + 64 * kMiB;
}
// FAT32 cannot hold a file of 4 GiB or more.
inline bool FitsFilesystem(uint64_t largest, long fs_type) {
  return !(fs_type == 0x4d44 && largest >= 4096ULL * kMiB);
}

inline std::string Hex(const uint8_t* d, size_t n) {
  static const char* x = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; i++) s += {x[d[i] >> 4], x[d[i] & 15]};
  return s;
}
inline std::string IdHash(const std::string& id) {
  uint8_t d[SHA256_DIGEST_LENGTH];
  SHA256(reinterpret_cast<const uint8_t*>(id.data()), id.size(), d);
  return Hex(d, sizeof(d));
}

struct Entry {
  std::string part, sha;
  uint64_t size = 0;
};
struct Manifest {
  std::string id;  // IdHash(device:serial), never the serial itself
  std::vector<Entry> entries;
};
inline std::string Format(const Manifest& m) {
  std::string s = "id " + m.id + "\n";
  for (auto& e : m.entries) s += e.sha + " " + std::to_string(e.size) + " " + e.part + "\n";
  return s;
}
inline bool Parse(const std::string& text, Manifest* m) {
  std::istringstream in(text);
  std::string word;
  if (!(in >> word) || word != "id" || !(in >> m->id) || m->id.size() != 64) return false;
  Entry e;
  while (in >> e.sha >> e.size >> e.part) {
    if (e.sha.size() != 64 || e.part.find('/') != std::string::npos || !e.size) return false;
    m->entries.push_back(e);
  }
  return in.eof();
}

using Progress = std::function<void(uint64_t done)>;

inline bool ReadAll(int fd, uint8_t* buf, size_t len, off_t at) {
  for (size_t off = 0; off < len;) {
    ssize_t n = pread(fd, buf + off, len - off, at + off);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    off += n;
  }
  return true;
}
inline bool WriteAll(int fd, const uint8_t* buf, size_t len, off_t at) {
  for (size_t off = 0; off < len;) {
    ssize_t n = pwrite(fd, buf + off, len - off, at + off);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    off += n;
  }
  return true;
}

// SHA-256 of the first size bytes of fd, read in 1 MiB steps.
inline bool HashFd(int fd, uint64_t size, std::string* out, const Progress& progress) {
  SHA256_CTX ctx;
  SHA256_Init(&ctx);
  std::vector<uint8_t> buf(kMiB);
  for (uint64_t off = 0; off < size;) {
    size_t n = std::min<uint64_t>(buf.size(), size - off);
    if (!ReadAll(fd, buf.data(), n, off)) return false;
    SHA256_Update(&ctx, buf.data(), n);
    off += n;
    progress(off);
  }
  uint8_t d[SHA256_DIGEST_LENGTH];
  SHA256_Final(d, &ctx);
  *out = Hex(d, sizeof(d));
  return true;
}

// Partition -> new file <part>.img in dir, then read the file back and check.
inline bool BackupImage(int partition, uint64_t size, int dir, const std::string& part,
                        Entry* entry, const Progress& progress) {
  std::string name = part + ".img";
  int out = openat(dir, name.c_str(), O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
  if (out < 0) return false;
  SHA256_CTX ctx;
  SHA256_Init(&ctx);
  std::vector<uint8_t> buf(kMiB);
  bool ok = size > 0;
  for (uint64_t off = 0; ok && off < size;) {
    size_t n = std::min<uint64_t>(buf.size(), size - off);
    ok = ReadAll(partition, buf.data(), n, off) && WriteAll(out, buf.data(), n, off);
    if (!ok) break;
    SHA256_Update(&ctx, buf.data(), n);
    off += n;
    progress(off / 2);
  }
  uint8_t d[SHA256_DIGEST_LENGTH];
  SHA256_Final(d, &ctx);
  std::string sha = Hex(d, sizeof(d)), check;
  ok = ok && fsync(out) == 0 &&
       HashFd(out, size, &check, [&](uint64_t n) { progress(size / 2 + n / 2); }) &&
       check == sha;
  struct stat st{};
  ok = ok && fstat(out, &st) == 0 && uint64_t(st.st_size) == size;
  if (close(out) != 0) ok = false;
  if (!ok) {
    unlinkat(dir, name.c_str(), 0);
    return false;
  }
  *entry = {part, sha, size};
  return true;
}

// The image matches its manifest line and fits the partition.
inline std::string VerifyImage(int dir, const Entry& e, uint64_t partition_size,
                               const Progress& progress) {
  if (e.size > kRestoreLimit) return e.part + ": too large to restore here";
  if (e.size > partition_size) return e.part + ": image larger than partition";
  int fd = openat(dir, (e.part + ".img").c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
  if (fd < 0) return e.part + ": image missing";
  struct stat st{};
  std::string sha;
  bool ok = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && uint64_t(st.st_size) == e.size &&
            HashFd(fd, e.size, &sha, progress) && sha == e.sha;
  close(fd);
  return ok ? std::string{} : e.part + ": checksum mismatch";
}

// Load into RAM, check again, write, read the partition back and compare.
inline std::string WriteImage(int dir, const Entry& e, int partition, const Progress& progress) {
  if (e.size > kRestoreLimit) return e.part + ": too large";
  int fd = openat(dir, (e.part + ".img").c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
  if (fd < 0) return e.part + ": image missing";
  std::vector<uint8_t> data(e.size);
  bool ok = ReadAll(fd, data.data(), data.size(), 0);
  close(fd);
  uint8_t d[SHA256_DIGEST_LENGTH];
  SHA256(data.data(), data.size(), d);
  if (!ok || Hex(d, sizeof(d)) != e.sha) return e.part + ": image changed, nothing written";
  for (uint64_t off = 0; off < e.size;) {
    size_t n = std::min<uint64_t>(kMiB, e.size - off);
    if (!WriteAll(partition, data.data() + off, n, off)) return e.part + ": write failed";
    off += n;
    progress(off / 2);
  }
  std::string back;
  if (fsync(partition) != 0 ||
      !HashFd(partition, e.size, &back, [&](uint64_t n) { progress(e.size / 2 + n / 2); }) ||
      back != e.sha)
    return e.part + ": written but read-back differs";
  return {};
}

// Restore a set: every image is verified first; any failure means no writes.
struct Target {
  std::function<uint64_t(const std::string&)> size;  // 0 if absent
  std::function<int(const std::string&)> open;       // writable fd or -1
};
inline std::string RestoreSet(int dir, const std::vector<Entry>& chosen, const Target& target,
                              const std::function<void(float)>& progress) {
  uint64_t total = 0, done = 0;
  for (auto& e : chosen) total += 2 * e.size;
  total = std::max<uint64_t>(total, 1);
  auto step = [&](uint64_t base) {
    return [&, base](uint64_t n) { progress(float(base + n) / total); };
  };
  for (auto& e : chosen) {
    auto why = VerifyImage(dir, e, target.size(e.part), step(done));
    if (!why.empty()) return "Nothing written. " + why;
    done += e.size;
  }
  for (auto& e : chosen) {
    int fd = target.open(e.part);
    if (fd < 0) return e.part + ": cannot open partition";
    auto why = WriteImage(dir, e, fd, step(done));
    close(fd);
    if (!why.empty()) return why;
    done += e.size;
  }
  return {};
}
}  // namespace backup_set

#ifndef CUSTOM_BACKUP_HOST
#include <android-base/file.h>
#include <android-base/properties.h>
#include <linux/fs.h>
#include <sys/ioctl.h>
#include <sys/statvfs.h>

#include "recovery_ui/device.h"
#include "recovery_ui/custom_backup.h"
#include "volclient.h"

namespace backup_set {
inline std::string Block(const std::string& part) {
  return "/dev/block/bootdevice/by-name/" + part;
}
inline uint64_t PartitionSize(const std::string& part) {
  int fd = open(Block(part).c_str(), O_RDONLY | O_CLOEXEC);
  uint64_t size = 0;
  struct stat st{};
  if (fd < 0) return 0;
  if (fstat(fd, &st) != 0 || !S_ISBLK(st.st_mode) || ioctl(fd, BLKGETSIZE64, &size) != 0)
    size = 0;
  close(fd);
  return size;
}
inline std::string HumanSize(uint64_t b) {
  char s[32];
  if (b >= 1024 * kMiB)
    snprintf(s, sizeof(s), "%.1f GB", b / double(1024 * kMiB));
  else
    snprintf(s, sizeof(s), "%llu MB", (unsigned long long)((b + kMiB - 1) / kMiB));
  return s;
}
inline std::string RomVersion() {
  for (const char* f : {"/mnt/system/system/build.prop", "/system_root/system/build.prop",
                        "/mnt/system/build.prop"}) {
    std::string text;
    if (!android::base::ReadFileToString(f, &text)) continue;
    for (const char* k : {"ro.build.display.id", "ro.system.build.version.incremental"}) {
      auto v = PropValue(text, k);
      if (!v.empty()) return v;
    }
  }
  return "rom";  // not the recovery's own build: that would mislabel the set
}

struct Place {
  std::string label, root, volume;  // volume id to unmount afterwards, if any
  bool adb = false;
};

class Session {
 public:
  explicit Session(Device* device) : device_(device), ui_(device->GetUI()) {}
  size_t Choose(const std::vector<std::string>& header, const std::vector<std::string>& items,
                size_t initial = 0) {
    return ui_->ShowMenu(header, items, initial, true,
                         std::bind(&Device::HandleMenuKey, device_, std::placeholders::_1,
                                   std::placeholders::_2));
  }
  void Message(const std::string& text) {
    ui_->Print("%s\n", text.c_str());
    Choose({text}, {"Back"});
  }
  bool Confirm(const std::vector<std::string>& header, const std::string& yes) {
    return Choose(header, {"Cancel", yes}) == 1;
  }
  // Checklist: rows toggle, "Continue" returns true.
  bool Pick(const std::string& title, const std::vector<std::string>& labels,
            std::vector<bool>* on) {
    size_t sel = 0;
    for (;;) {
      std::vector<std::string> items{"Continue", "Back"};
      for (size_t i = 0; i < labels.size(); i++)
        items.push_back(std::string((*on)[i] ? "[x] " : "[ ] ") + labels[i]);
      sel = Choose({title, "Tap to select"}, items, sel);
      if (sel == 0) return std::find(on->begin(), on->end(), true) != on->end();
      if (sel >= items.size() || sel == 1) return false;
      (*on)[sel - 2] = !(*on)[sel - 2];
    }
  }
  bool ChoosePlace(const std::string& title, bool allow_adb, Place* place) {
    std::vector<Place> places;
    struct statfs fs{};
    if (statfs("/data/media/0", &fs) == 0 && access("/data/media/0", W_OK) == 0)
      places.push_back({"Internal storage", "/data/media/0", "", false});
    auto manager = android::volmgr::VolumeManager::Instance();
    volumes_.clear();
    manager->getVolumeInfo(volumes_);
    for (auto& v : volumes_)
      if (v.mMountable && v.mId.rfind("public:", 0) == 0)
        places.push_back({v.mLabel.empty() ? "External storage" : v.mLabel, "", v.mId, false});
    if (allow_adb) places.push_back({"ADB (copy with adb pull)", "/tmp", "", true});
    std::vector<std::string> labels;
    for (auto& p : places) labels.push_back(p.label);
    if (places.empty()) {
      Message("No storage: decrypt data or insert microSD");
      return false;
    }
    size_t i = Choose({title}, labels);
    if (i >= places.size()) return false;
    *place = places[i];
    if (!place->volume.empty()) {
      if (!manager->volumeMount(place->volume)) {
        Message("Mount failed");
        return false;
      }
      for (auto& v : volumes_)
        if (v.mId == place->volume) place->root = v.mPath;
      mounted_ = place->volume;
    }
    return true;
  }
  ~Session() {
    if (!mounted_.empty()) android::volmgr::VolumeManager::Instance()->volumeUnmount(mounted_);
  }
  RecoveryUI* ui() { return ui_; }

 private:
  Device* device_;
  RecoveryUI* ui_;
  std::vector<android::volmgr::VolumeInfo> volumes_;
  std::string mounted_;
};

inline std::string DeviceId() {
  auto serial = android::base::GetProperty("ro.boot.serialno", "");
  if (android::base::GetProperty("ro.product.device", "") != "a52sxq" || serial.empty() ||
      serial == "unknown")
    return {};
  return IdHash("a52sxq:" + serial);
}

inline int OpenDir(const std::string& path, bool create) {
  if (create) mkdir(path.c_str(), 0700);
  return open(path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}

inline void RunBackup(Session& s, const std::string& id) {
  std::vector<std::string> labels;
  std::vector<bool> on;
  std::vector<uint64_t> sizes;
  std::vector<std::string> names;
  for (auto& p : Parts()) {
    uint64_t size = PartitionSize(p.name);
    if (!size) continue;
    names.push_back(p.name);
    sizes.push_back(size);
    std::string label = std::string(p.name) + "  " + HumanSize(size);
    if (std::string(p.name) == "super") label += "  (large: system, vendor, product)";
    if (NeedsSecondConfirm(p.name)) label += "  (read-only copy)";
    labels.push_back(label);
    on.push_back(p.default_on);
  }
  if (names.empty()) return s.Message("No partitions found");
  if (!s.Pick("Back up partitions", labels, &on)) return;
  uint64_t need = 0, largest = 0;
  for (size_t i = 0; i < names.size(); i++)
    if (on[i]) need += sizes[i], largest = std::max(largest, sizes[i]);
  Place place;
  if (!s.ChoosePlace("Save backup to", largest <= kAdbLimit && need <= kAdbLimit, &place)) return;
  std::string root = place.root + (place.adb ? "/backups" : "/Backups");
  const Owner owner = OwnerFor(root);
  auto own = [&](int fd, bool dir) {
    if (owner.uid >= 0 && fchown(fd, owner.uid, owner.gid) != 0) return false;
    return fchmod(fd, dir ? owner.dir : owner.file) == 0;
  };
  int top = OpenDir(root, true);
  if (top >= 0) own(top, true);
  if (top < 0) return s.Message("Cannot create " + root);
  struct statfs fs{};
  struct statvfs vfs{};
  bool room = fstatfs(top, &fs) == 0 && fstatvfs(top, &vfs) == 0;
  uint64_t free_bytes = room ? uint64_t(vfs.f_bavail) * vfs.f_frsize : 0;
  if (!room || !FitsFree(need, free_bytes)) {
    close(top);
    return s.Message("Not enough space: need " + HumanSize(need) + ", free " +
                     HumanSize(free_bytes));
  }
  if (!FitsFilesystem(largest, fs.f_type)) {
    close(top);
    return s.Message("FAT32 cannot hold a 4 GB image. Use internal storage or exFAT.");
  }
  auto folder = FolderName(time(nullptr), RomVersion(), [&](const std::string& n) {
    return faccessat(top, n.c_str(), F_OK, 0) == 0;
  });
  if (!s.Confirm({"Back up " + HumanSize(need) + " to", root + "/" + folder,
                  "Free " + HumanSize(free_bytes)},
                 "Back up")) {
    close(top);
    return;
  }
  int dir = -1;
  if (mkdirat(top, folder.c_str(), 0700) == 0)
    dir = openat(top, folder.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (dir < 0 || !own(dir, true)) {
    if (dir >= 0) close(dir);
    close(top);
    return s.Message("Cannot create backup folder");
  }
  auto ui = s.ui();
  ui->SetEnableReboot(false);
  ui->SetProgressType(RecoveryUI::DETERMINATE);
  ui->ShowProgress(1, 0);
  Manifest m{id, {}};
  std::string error;
  uint64_t done = 0;
  for (size_t i = 0; i < names.size() && error.empty(); i++) {
    if (!on[i]) continue;
    ui->Print("Backing up %s (%s)\n", names[i].c_str(), HumanSize(sizes[i]).c_str());
    int fd = open(Block(names[i]).c_str(), O_RDONLY | O_CLOEXEC);
    Entry e;
    if (fd < 0 || !BackupImage(fd, sizes[i], dir, names[i], &e, [&](uint64_t n) {
          ui->SetProgress(float(done + n) / need);
        }))
      error = "Backup of " + names[i] + " failed";
    if (fd >= 0) close(fd);
    done += sizes[i];
    if (error.empty()) {
      int img = openat(dir, (names[i] + ".img").c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
      if (img < 0 || !own(img, false)) error = "Cannot set owner of " + names[i] + ".img";
      if (img >= 0) close(img);
    }
    if (error.empty()) {
      ui->Print("  sha256 %s\n", e.sha.c_str());
      m.entries.push_back(e);
    }
  }
  if (error.empty()) {
    auto text = Format(m);
    int fd = openat(dir, kManifest, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0 || !WriteAll(fd, reinterpret_cast<const uint8_t*>(text.data()), text.size(), 0) ||
        !own(fd, false) || fsync(fd) != 0 || fsync(dir) != 0)
      error = "Cannot write manifest";
    if (fd >= 0) close(fd);
  }
  ui->SetProgressType(RecoveryUI::EMPTY);
  ui->SetEnableReboot(true);
  close(dir);
  close(top);
  if (!error.empty()) return s.Message(error + ". Folder " + folder + " is incomplete.");
  s.Message(place.adb ? "Done. On the PC: adb pull " + root + "/" + folder
                      : "Backup verified: " + folder);
}

inline void RunRestore(Session& s, const std::string& id) {
  Place place;
  if (!s.ChoosePlace("Restore from", true, &place)) return;
  std::string root = place.root + (place.adb ? "/backups" : "/Backups");
  std::vector<std::string> folders;
  if (DIR* d = opendir(root.c_str())) {
    while (auto* de = readdir(d)) {
      std::string n = de->d_name;
      if (n[0] != '.' && faccessat(dirfd(d), (n + "/" + kManifest).c_str(), R_OK, 0) == 0)
        folders.push_back(n);
    }
    closedir(d);
  }
  if (folders.empty()) return s.Message("No backups in " + root);
  std::sort(folders.rbegin(), folders.rend());
  size_t f = s.Choose({"Choose backup", root}, folders);
  if (f >= folders.size()) return;
  int dir = OpenDir(root + "/" + folders[f], false);
  std::string text;
  Manifest m;
  if (dir < 0 || !android::base::ReadFileToString(root + "/" + folders[f] + "/" + kManifest, &text) ||
      !Parse(text, &m)) {
    if (dir >= 0) close(dir);
    return s.Message("Manifest unreadable");
  }
  if (m.id != id) {
    close(dir);
    return s.Message("This backup was made on another phone");
  }
  std::vector<std::string> labels;
  std::vector<bool> on;
  for (auto& e : m.entries) {
    std::string label = e.part + "  " + HumanSize(e.size);
    if (e.size > kRestoreLimit) label += "  (backup only)";
    if (NeedsSecondConfirm(e.part)) label += "  (asks again)";
    labels.push_back(label);
    on.push_back(e.size <= kRestoreLimit && !NeedsSecondConfirm(e.part));
  }
  if (!s.Pick("Restore partitions", labels, &on)) {
    close(dir);
    return;
  }
  std::vector<Entry> chosen;
  std::string list;
  for (size_t i = 0; i < m.entries.size(); i++) {
    if (!on[i]) continue;
    auto& e = m.entries[i];
    if (NeedsSecondConfirm(e.part) &&
        !s.Confirm({"Write " + e.part + "?", "It holds IMEI and radio calibration.",
                    "A wrong image can leave the phone without network."},
                   "Yes, write " + e.part))
      continue;
    chosen.push_back(e);
    list += (list.empty() ? "" : ", ") + e.part;
  }
  if (chosen.empty() ||
      !s.Confirm({"Overwrite " + list + "?", "From " + folders[f],
                  "Every image is checked before anything is written."},
                 "Restore")) {
    close(dir);
    return;
  }
  auto ui = s.ui();
  ui->SetEnableReboot(false);
  ui->SetProgressType(RecoveryUI::DETERMINATE);
  ui->ShowProgress(1, 0);
  ui->Print("Restoring %s\n", list.c_str());
  auto result = RestoreSet(
      dir, chosen,
      {PartitionSize,
       [](const std::string& p) { return open(Block(p).c_str(), O_RDWR | O_CLOEXEC); }},
      [&](float v) { ui->SetProgress(v); });
  ui->SetProgressType(RecoveryUI::EMPTY);
  ui->SetEnableReboot(true);
  close(dir);
  s.Message(result.empty() ? "Restored and verified " + list : result);
}
}  // namespace backup_set

inline void CustomBackupSet(Device* device, bool restore) {
  backup_set::Session session(device);
  auto id = backup_set::DeviceId();
  if (id.empty()) return session.Message("Cannot verify A52s identity");
  if (restore) {
    auto pick = session.Choose({"Restore"}, {"Backup set", "Older single image (.bak)"});
    if (pick == 1) return CustomBackup(device, true);
    if (pick != 0) return;
  }
  restore ? backup_set::RunRestore(session, id) : backup_set::RunBackup(session, id);
}
#endif
