#include "../../recovery_ui/include/recovery_ui/command_unlock.h"
#include <cassert>
using namespace command_unlock;
int main() {
  int mounts = 0, prompts = 0;
  bool locked = true, answer = true;
  Hooks h{ [&](std::string*) { ++mounts; return true; }, [&] { return locked; },
           [&] { ++prompts; if (answer) locked = false; return answer; }, nullptr };
  std::string msg;
  // Locked phone, package on internal storage: the unlock prompt comes first.
  assert(Prepare("/data/media/0/Download/K4_230.zip", h, &msg) == Gate::kInstall);
  assert(mounts == 1 && prompts == 1 && !locked);
  // One resolver for the gate and the installer: Android's names for user
  // storage are /data/media paths in recovery (2026-12-19: /sdcard passed the
  // gate, then SetupPackageMount found no volume for it and the install aborted).
  assert(Resolve("/sdcard/Download/a.zip") == "/data/media/0/Download/a.zip");
  assert(Resolve("/storage/emulated/0/Download/a.zip") == "/data/media/0/Download/a.zip");
  assert(Resolve("/storage/emulated/10/a.zip") == "/data/media/10/a.zip");
  assert(Resolve("/storage/emulated/x/a.zip") == "/storage/emulated/x/a.zip");
  assert(Resolve("/data/media/0/a.zip") == "/data/media/0/a.zip" && Resolve("/cache/a.zip") == "/cache/a.zip");
  // /sdcard is the same storage.
  locked = true;
  assert(Prepare("/sdcard/Download/a.zip", h, &msg) == Gate::kInstall && prompts == 2);
  // No lock: installs directly, no prompt.
  locked = false;
  assert(Prepare("/data/media/0/Download/a.zip", h, &msg) == Gate::kInstall && prompts == 2);
  // Not on user storage: never prompts.
  locked = true;
  assert(Prepare("/cache/a.zip", h, &msg) == Gate::kInstall && prompts == 2 && mounts == 3);
  assert(Prepare("/data/ota_package/a.zip", h, &msg) == Gate::kInstall && prompts == 2 && mounts == 4);
  // Skip: error message, no install; the failure keeps recovery on screen.
  answer = false;
  assert(Prepare("/data/media/0/Download/a.zip", h, &msg) == Gate::kSkipped);
  assert(prompts == 3 && msg.find("skipped") != std::string::npos);
  assert(StayAfterFailure(false));
  assert(!StayAfterFailure(true));
  // After the unlock: a successful install reboots, a failed or skipped one stays.
  assert(!ShowMenuAfter(true));
  assert(ShowMenuAfter(false));
}
