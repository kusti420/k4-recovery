#include <cassert>
#include <fstream>
#include "recovery_ui/command_unlock.h"
#include "recovery_ui/data_lock.h"
#include "recovery_ui/install_ux.h"
#include "recovery_ui/volume_use.h"

namespace custom_files {
struct Place { std::string label, path; };
}
struct VolumeInfo {
  std::string mId, mLabel, mPath;
  bool mMountable;
};
struct VolumeManager {
  bool card = false, succeeds = false;
  int attempts = 0;
  static VolumeManager* Instance() {
    static VolumeManager manager;
    return &manager;
  }
  void getVolumeInfo(std::vector<VolumeInfo>& volumes) {
    if (card) volumes.push_back({"public:1", "Card", "/storage/card", true});
  }
  bool volumeMount(const std::string&) { attempts++; return succeeds; }
};
bool (*mount_data)(std::string*) = nullptr;
bool DataIsEncrypted() { return false; }
int ensure_path_mounted(const char*) { return 0; }
#include "places.inc"

int main(int argc, char** argv) {
  assert(argc == 2 && chroot(argv[1]) == 0 && chdir("/") == 0);
  std::ofstream("/tmp/recovery.log") << "test";
  std::ofstream("/data/media/0/Download/one.zip") << "one";
  std::ofstream("/data/media/0/Download/two.zip") << "two";
  std::ofstream("/storage/card/card.zip") << "card";
  auto& vm = *VolumeManager::Instance();
  int bad = 0, cases = 0;
  auto check = [&](bool ok, const char* message) {
    if (!ok) {
      fprintf(stderr, "case %d: %s\n", cases, message);
      bad++;
    }
  };
  const std::string root = "/data/media/0";
  for (bool data : {true, false}) for (bool locked : {false, true}) {
    for (int card = 0; card < 4; ++card) {
      ++cases;
      std::ofstream mounts("/proc/self/mounts");
      if (data) mounts << "dev /data ext4 rw 0 0\n";
      if (card == 2) mounts << "dev /storage/card vfat rw 0 0\n";
      mounts.close();
      if (locked) std::ofstream(kDataLockFile) << "pin";
      else unlink(kDataLockFile);
      vm = {card != 0, card == 1, 0};
      std::vector<std::string> mounted;
      auto places = StoragePlaces(&mounted);
      bool internal = data && !locked;
      bool external = card == 1 || card == 2;
      std::string expected = internal ? root : external ? "/storage/card" : "/";
      check(places.front().path == expected, "wrong Files root");
      check(places.size() == size_t(1 + internal + external), "wrong shortcuts");
      check(mounted.size() == size_t(card == 1) && vm.attempts == (card == 1 || card == 3),
            "incorrect SD ownership");
      for (std::string last_install_dir : {std::string(), root + "/Download", std::string("/storage/card")}) {
        bool resume_card = external && last_install_dir == "/storage/card";
#include "start.inc"
        check(start == (resume_card ? "/storage/card" : internal ? root + "/Download" : expected), "wrong picker start");
        auto files = install_ux::List(start, true);
        if (internal && !resume_card) check(files.size() == 2, "missing two internal ZIPs");
        else if (external) check(files.size() == 1 && files.front().name == "card.zip", "missing SD ZIP");
      }
      std::string log = "/tmp/recovery.log", note;
#include "save.inc"
      check(internal ? note.find("Log saved to " + root + "/") == 0 && access(saved.c_str(), F_OK) == 0
                     : saved.empty(), "wrong Save log target");
      if (!saved.empty()) unlink(saved.c_str());
    }
  }
  check(command_unlock::Resolve("/sdcard") == root, "bare alias");
  check(command_unlock::Resolve("/sdcard/Download/one.zip") == root + "/Download/one.zip", "package alias");
  check(command_unlock::Resolve("/sdcard2") == "/sdcard2", "removable alias");
  printf("%d storage scenarios, %d mismatches\n", cases, bad);
  return bad != 0;
}
