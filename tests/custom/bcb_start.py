#!/usr/bin/env python3
"""Replay the menu branch with fake operation boundaries and an in-memory BCB."""
from pathlib import Path
import subprocess
import tempfile

r = Path("recovery.cpp").read_text()
i = Path("install/install.cpp").read_text()
f = Path("install/fuse_install.cpp").read_text()
a = Path("install/adb_install.cpp").read_text()
menu = r[r.index("case Device::APPLY_UPDATE:"):].split("if (status == INSTALL_REBOOT_RECOVERY)", 1)[0]
local = r.split("static InstallResult InstallLocal(", 1)[1].split("\n}", 1)[0]
def start(src):
    return "\n".join(line for line in src.splitlines() if "manual_install.Start()" in line)

# Keep each marker in its original phase. Extracting all Start calls together
# would hide a write before signature consent or updater command validation.
package = i.split("InstallResult InstallPackage(", 1)[1].split("\n}", 1)[0]
verify = i.split("static InstallResult VerifyAndInstallPackage(", 1)[1].split("\n}", 1)[0]
binary = i.split("static InstallResult TryUpdateBinary(", 1)[1].split("\n}", 1)[0]
decline = verify.split("if (!ContinueDespite(", 1)[1].split(" {", 1)[0]
assert "ManualInstall::Risk::kUnsigned" in decline
assert "return INSTALL_CORRUPT;" in verify.split(decline, 1)[1].split("}", 1)[0]
preflight, launch = binary.split("if (!kernel_lock.Acquire())", 1)

code = r"""
#include "recovery_ui/include/recovery_ui/manual_install.h"
#include <sys/stat.h>
#include <cstdio>
#include <string>
struct UI { void ShowText(bool) {} };
struct Device {
  enum BuiltinAction { APPLY_UPDATE, APPLY_ADB_SIDELOAD, ENTER_RESCUE, REBOOT };
  ManualInstall manual_install;
};
struct Paths {
  static Paths Get() { return {}; }
  std::string temporary_log_file() { return ""; }
};
namespace custom_settings {
struct AwakeWhileInstalling { explicit AwakeWhileInstalling(UI*) {} };
void KeepAdbSettingAfterSideload() {}
bool RebootAfterSideload() { return false; }
}
enum Result { INSTALL_NONE, INSTALL_SUCCESS, INSTALL_REBOOT, INSTALL_CORRUPT, INSTALL_ERROR };
int writes, failures, checks;
void WriteUpdateInProgress() { ++writes; }
void check(bool good, const char* what) {
  ++checks;
  if (!good) { ++failures; fprintf(stderr, "%s\n", what); }
}
enum Event { Cancel, Reject, Decline, SetupError, Zip, Queue, Image, Wipe } event;
bool ContinueDespite(Device*, ManualInstall::Risk, bool) { return false; }
Result apply_update_menu(Device* device, Device::BuiltinAction*) {
  check(!writes, "marker before action");
  if (event == Cancel) return INSTALL_NONE;
  if (event == Reject) return INSTALL_ERROR;
  if (event == Image) {
""" + start(local) + """
  } else if (event == Wipe) {
""" + start(a) + """
  } else {
    for (int j=0; j<(event==Queue ? 3 : 1); ++j) {
""" + start(package) + start(verify) + """
      if (event == Decline) {
        bool names_device=true;
        if (!ContinueDespite(""" + decline + """ {
          check(!writes, "marker before signature consent");
          return INSTALL_CORRUPT;
        }
      }
""" + start(preflight) + """
      if (event == SetupError) {
        check(!writes, "marker before updater setup succeeded");
        return INSTALL_ERROR;
      }
""" + start(launch) + """
      check(writes==1, "package marker missing or duplicated");
    }
  }
  check(writes==1, "missing start");
  return INSTALL_ERROR;
}
Result ApplyFromAdb(Device* device, bool rescue, Device::BuiltinAction* action) {
  check(device->manual_install.active()!=rescue, "wrong install mode");
  return apply_update_menu(device, action);
}
Device::BuiltinAction run(Device* device, Device::BuiltinAction chosen_action, bool& update_in_progress) {
  UI display, *ui=&display;
  bool save_current_log=false;
  Result status=INSTALL_NONE;
  switch(chosen_action) {
""" + menu + """
    break;
  }
  default: break;
  }
  return chosen_action;
}
int main() {
  Device d;
  int cases=0;
  for (auto action : {Device::APPLY_UPDATE, Device::APPLY_ADB_SIDELOAD, Device::ENTER_RESCUE})
    for (auto e : {Cancel, Reject, Decline, SetupError, Zip, Queue, Image, Wipe}) {
      if ((e==Image || e==Queue) && action!=Device::APPLY_UPDATE) continue;
      if (e==Wipe && action!=Device::ENTER_RESCUE) continue;
      for(bool prior : {false,true}) {
        ++cases;
        event=e;
        writes=0;
        bool warning=prior;
        run(&d,action,warning);
        bool began=e!=Cancel && e!=Reject && e!=Decline && e!=SetupError;
        check(writes==int(began), "wrong write count");
        check(warning==(prior || began), "wrong reboot warning");
        check(!d.manual_install.active(), "mode leaked");
      }
    }
  printf("%d cases, %d assertions, %d failures\\n",cases,checks,failures);
  return failures!=0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = tmp + "/bcb"
    subprocess.run(["g++", "-std=c++17", "-I.", "-x", "c++", "-", "-o", exe], input=code, text=True, check=True)
    if subprocess.run([exe]).returncode:
        raise SystemExit(1)

# Check the actual dispatch routes feeding the replayed boundaries.
call = "device->manual_install.Start();"
assert "update_bootloader_message(" not in f
assert local.index("BrowseDirectory(") < local.index("ImageConfirmHeaders(") < local.index("BLKGETSIZE64") < local.index(call) < local.index("custom::flash(")
assert i.count(call) == 1
assert launch.index("return INSTALL_ERROR;") < launch.index(call) < launch.index("pid_t pid = fork();")
assert verify.index(decline) < verify.index("TryUpdateBinary(")
assert package.index("setup_install_mounts() !=") < package.index("result = VerifyAndInstallPackage(")
assert a.index("command_map.emplace(MinadbdCommand::kWipeData") < a.index(call) < a.index("WipeData(device)")
for path in [local, f.split("InstallResult ApplyFromStorage(")[1], Path("recovery_ui/custom_install_queue.h").read_text()]:
    assert path.index("BrowseDirectory(") < path.index("InstallWithFuseFromPath(")
for path in [a, f, Path("install/virtiofs_install.cpp").read_text()]:
    assert "InstallPackage(package.get()," in path
assert r.count("WriteUpdateInProgress();") == 1
assert "set_retry_bootloader_message(retry_count + 1, args)" in r
print("ZIP/map, queue, storage, virtiofs, ADB, rescue, image and OTA retry routes checked")
