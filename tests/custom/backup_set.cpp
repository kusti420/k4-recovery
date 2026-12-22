#define CUSTOM_BACKUP_HOST
#define OPENSSL_SUPPRESS_DEPRECATED
#include <cassert>
#include <cstdlib>
#include <set>

#include "../../recovery_ui/custom_backup_set.h"
using namespace backup_set;
static std::vector<uint8_t> Read(int fd, size_t n) {
  std::vector<uint8_t> v(n);
  assert(ReadAll(fd, v.data(), n, 0));
  return v;
}
int main() {
  setenv("TZ", "UTC", 1);
  tzset();
  // Naming: readable stamp, sanitised version, same-minute collision.
  time_t t = 1797676200;  // 2026-12-19 10:30 UTC
  std::set<std::string> have;
  auto exists = [&](const std::string& n) { return have.count(n) > 0; };
  assert(FolderName(t, "9.3.228 (a52sxq)", exists) == "2026-12-19_1030_9.3.228--a52sxq-");
  assert(FolderName(t, "../x", exists) == "2026-12-19_1030_x");
  assert(FolderName(t, "", exists) == "2026-12-19_1030_unknown");
  have.insert("2026-12-19_1030_v1");
  assert(FolderName(t, "v1", exists) == "2026-12-19_1030_v1_2");
  assert(Sanitize(std::string(80, 'a')).size() == 40);
  assert(PropValue("a=1\nro.build.display.id=X 9\n", "ro.build.display.id") == "X 9");
  // Free space: margin required, FAT32 4 GiB limit.
  assert(FitsFree(100 * kMiB, 200 * kMiB));
  assert(!FitsFree(100 * kMiB, 160 * kMiB));
  assert(!FitsFree(100 * kMiB, 100 * kMiB));
  assert(!FitsFilesystem(4096 * kMiB, 0x4d44) && FitsFilesystem(4095 * kMiB, 0x4d44));
  assert(FitsFilesystem(8192 * kMiB, 0xEF53));
  // Second confirm for identity and radio partitions only.
  assert(NeedsSecondConfirm("efs") && NeedsSecondConfirm("modem") && NeedsSecondConfirm("sec_efs"));
  assert(!NeedsSecondConfirm("boot") && !NeedsSecondConfirm("efs2"));
  // Manifest round trip, malformed rejected, no raw id.
  Manifest m{IdHash("a52sxq:TEST"), {{"boot", std::string(64, 'a'), 5}}};
  Manifest back;
  assert(Parse(Format(m), &back) && back.id == m.id && back.entries.size() == 1 &&
         back.entries[0].size == 5);
  Manifest bad;
  assert(!Parse("id short\n", &bad));
  Manifest bad2;
  assert(!Parse("id " + m.id + "\n" + std::string(64, 'a') + " 5 ../boot\n", &bad2));
  // Only partitions a backup makes: an edited manifest cannot aim a restore at the bootloader.
  for (const char* part : {"abl", "xbl", "vbmeta", "..", "userdata"}) {
    Manifest other;
    assert(!Parse("id " + m.id + "\n" + std::string(64, 'a') + " 5 " + part + "\n", &other));
  }
  Manifest modem;
  assert(Parse("id " + m.id + "\n" + std::string(64, 'a') + " 5 modem\n", &modem));
  assert(Format(m).find("TEST") == std::string::npos);

  char tmpl[] = "/tmp/backup_set.XXXXXX";
  assert(mkdtemp(tmpl));
  int dir = open(tmpl, O_RDONLY | O_DIRECTORY);
  // Fake partitions as files.
  const size_t n = 3 * kMiB + 17;
  std::map<std::string, int> parts;
  std::map<std::string, std::vector<uint8_t>> data;
  for (auto name : {"boot", "dtbo", "efs"}) {
    std::string p = std::string(tmpl) + "/part_" + name;
    parts[name] = open(p.c_str(), O_RDWR | O_CREAT, 0600);
    data[name] = std::vector<uint8_t>(n, uint8_t(name[0]));
    assert(WriteAll(parts[name], data[name].data(), n, 0));
  }
  auto none = [](uint64_t) {};
  std::vector<Entry> set;
  for (auto& [name, fd] : parts) {
    Entry e;
    assert(BackupImage(fd, n, dir, name, &e, none));
    set.push_back(e);
  }
  Entry dup;
  assert(!BackupImage(parts["boot"], n, dir, "boot", &dup, none));  // never overwrite
  auto target = Target{[&](const std::string&) { return uint64_t(n); },
                       [&](const std::string& p) { return dup2(parts[p], 100 + parts[p]); }};
  // Wipe the fake partitions, corrupt one image: nothing may be written.
  auto zero = [&]() {
    std::vector<uint8_t> z(n);
    for (auto& [name, fd] : parts) assert(WriteAll(fd, z.data(), n, 0));
  };
  zero();
  int img = openat(dir, "efs.img", O_RDWR);
  assert(pwrite(img, "X", 1, 1000) == 1);
  auto r = RestoreSet(dir, set, target, [](float) {});
  assert(r.find("Nothing written") == 0);
  for (auto& [name, fd] : parts) assert(Read(fd, n) == std::vector<uint8_t>(n));
  // Image too big for the partition: nothing written either.
  assert(pwrite(img, &data["efs"][1000], 1, 1000) == 1);
  close(img);
  auto small = Target{[&](const std::string& p) { return p == "efs" ? uint64_t(n - 1) : uint64_t(n); },
                      target.open};
  assert(RestoreSet(dir, set, small, [](float) {}).find("Nothing written") == 0);
  for (auto& [name, fd] : parts) assert(Read(fd, n) == std::vector<uint8_t>(n));
  // Good set restores and verifies.
  float last = 0;
  assert(RestoreSet(dir, set, target, [&](float v) { assert(v >= last - 1e-6); last = v; }).empty());
  assert(last > 0.99f);
  for (auto& [name, fd] : parts) assert(Read(fd, n) == data[name]);
  // Truncated image is caught.
  img = openat(dir, "boot.img", O_RDWR);
  assert(ftruncate(img, n - 1) == 0);
  close(img);
  assert(!RestoreSet(dir, set, target, [](float) {}).empty());
  system((std::string("rm -rf ") + tmpl).c_str());
}
