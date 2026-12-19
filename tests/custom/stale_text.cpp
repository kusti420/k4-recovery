// No stale state text (owner, 2026-12-19): after the pattern was entered the
// console still said "Package is on locked internal storage: enter the screen
// lock." A line about a passing state (locked, enter X, waiting, starting,
// decrypt steps) must not be visible once that state is over: not in the
// console, the Activity panel or its detail. Drives the state sequences with
// the real ComputeActivity/StartupState (dashboard.inc), command_unlock.h and
// ui_text.h, then sweeps every ui->Print in the tree for such a line.
#include <cstdio>
#include <dirent.h>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>
#include "mock_ui.h"
#include "../../recovery_ui/include/recovery_ui/command_unlock.h"
#include "../../recovery_ui/include/recovery_ui/ui_text.h"

static int failures;
static void expect(bool ok, const char* phase, const std::string& what) {
  if (!ok) {
    fprintf(stderr, "FAIL %s: %s\n", phase, what.c_str());
    ++failures;
  }
}
static void put(const std::string& path, const std::string& text) {
  std::ofstream(path, std::ios::trunc) << text;
}
static std::string get(const std::string& path) {
  std::ifstream in(path);
  std::stringstream ss;
  ss << in.rdbuf();
  return ss.str();
}
// What the Activity panel shows after the state settled (arbiter hold, startup cache).
static ScreenRecoveryUI::Activity Settled(ScreenRecoveryUI& ui) {
  frame += 24 * 30;
  ui.ComputeActivity();
  frame += 24 * 30;
  return ui.ComputeActivity();
}
static void NoStale(const char* phase, const ScreenRecoveryUI::Activity& a) {
  expect(!ui_text::Transient(a.label), phase, "label \"" + a.label + "\"");
  expect(!ui_text::Transient(a.detail), phase, "detail \"" + a.detail + "\"");
}

// 1. Locked user 0 -> pattern given -> install (command-file path, recovery.cpp).
static void UnlockThenInstall(ScreenRecoveryUI& ui) {
  std::vector<std::string> console;
  bool locked = true;
  command_unlock::Hooks h;
  h.mount = [](std::string*) { return true; };
  h.locked = [&] { return locked; };
  h.prompt = [&] { locked = false; return true; };  // the pattern is entered
  h.say = [&](const std::string& l) { console.push_back(l); };
  std::string msg;
  expect(command_unlock::Prepare("/data/media/0/Download/rom.zip", h, &msg) == command_unlock::Gate::kInstall,
         "unlock", "install goes on");
  bool said = false;
  for (const auto& l : console) {
    expect(!ui_text::Transient(l), "unlock", "console \"" + l + "\"");
    said |= l == ui_text::kUnlocked;
  }
  expect(said, "unlock", "console says Data unlocked");
  // The install runs and fails: the panel names the error, not an older line.
  ui.last_step_ = "Package is on locked internal storage: enter the screen lock."; ui.op_.Step("Package is on locked internal storage: enter the screen lock.");
  ui.first_error_.clear();
  ui.current_icon_ = ScreenRecoveryUI::ERROR;
  NoStale("install error", Settled(ui));
  ui.current_icon_ = ScreenRecoveryUI::EMPTY;
}

// 2. Boot: automount -> ready, then a /data step on its own (install, Mount page).
static void MountsThenReady(ScreenRecoveryUI& ui, const std::string& root) {
  const std::string status = root + "/tmp/automount.status";
  put(root + "/proc/uptime", "30.0 10.0\n");
  put(root + "/proc/mounts", "/dev/sda1 / ext4 rw 0 0\n");
  // Automount off / no step running, encrypted, uptime < 120: nothing decrypts.
  unlink(status.c_str());
  android::base::props["ro.crypto.state"] = "encrypted";
  NoStale("no automount", Settled(ui));
  // Automount running: the step shows while it runs.
  put(status, "run:Mounting Data...\n");
  auto a = Settled(ui);
  expect(a.label.rfind("Starting", 0) == 0, "mounting", "label while mounting: " + a.label);
  put(status, "done:9 partitions mounted\n");
  put(root + "/proc/mounts", "/dev/sda1 / ext4 rw 0 0\n/dev/dm-0 /data f2fs rw 0 0\n");
  NoStale("ready", Settled(ui));
  // A later /data step (mount_data in data_decrypt.cpp): its run: lines end.
  const std::string before = get(status);
  put(status, "run:Data: user 0 DE key installed\n");
  const std::string after = ui_text::AfterDataStep(before);
  if (after.empty()) unlink(status.c_str());
  else put(status, after);
  a = Settled(ui);
  NoStale("data step over", a);
  expect(a.label == "Ready", "data step over", "label " + a.label);
  // Same, with no automount before it.
  put(status, "run:Data: user 0 DE key installed\n");
  if (ui_text::AfterDataStep("").empty()) unlink(status.c_str());
  NoStale("lone data step over", Settled(ui));
  android::base::props.erase("ro.crypto.state");
}

// 3. Sideload: waiting -> cancelled / done.
static void SideloadStartEnd(ScreenRecoveryUI& ui, const std::string& root) {
  ui.sideload_path_ = root + "/sideload.progress";
  sideload_status::Status s;
  s.state = "Waiting";
  sideload_status::Write(s, ui.sideload_path_.c_str(), wall_now());
  auto a = Settled(ui);
  expect(a.label.find("Waiting") != std::string::npos, "sideload", "label while waiting: " + a.label);
  sideload_status::Clear(ui.sideload_path_.c_str());  // ApplyFromAdb on cancel
  NoStale("sideload end", Settled(ui));
}

// 4. Every ui->Print in the tree: no line about a passing state.
static void Sweep(int* hits) {
  const std::regex call(R"((Print|PrintOnScreenOnly)\(\s*"((?:[^"\\]|\\.)*)\")");
  // Kept, with reason: rescue mode has no page of its own, the console is its
  // screen while it waits, and "Install from ADB complete" follows it.
  const std::vector<std::string> keep{ "Waiting for rescue commands" };
  for (const char* dir : { ".", "install", "recovery_ui" }) {
    DIR* d = opendir(dir);
    assert(d);
    while (dirent* e = readdir(d)) {
      std::string n = e->d_name;
      if (n.size() < 4 || (n.substr(n.size() - 4) != ".cpp" && n.substr(n.size() - 4) != ".inc")) continue;
      std::ifstream in(std::string(dir) + "/" + n);
      std::string line;
      for (int no = 1; std::getline(in, line); ++no) {
        for (std::sregex_iterator m(line.begin(), line.end(), call), end; m != end; ++m) {
          const std::string text = (*m)[2];
          if (!ui_text::Transient(text)) continue;
          bool kept = false;
          for (const auto& k : keep) kept |= text.find(k) != std::string::npos;
          if (kept) continue;
          ++*hits;
          expect(false, "sweep", std::string(dir) + "/" + n + ":" + std::to_string(no) + ": " + text);
        }
      }
    }
    closedir(d);
  }
}

int main() {
  // The classifier sees the owner's line and leaves results alone.
  assert(ui_text::Transient("Package is on locked internal storage: enter the screen lock."));
  assert(ui_text::Transient("Waiting for \"adb sideload file.zip\" from the PC..."));
  assert(ui_text::Transient("Data: user 0 DE key installed"));
  assert(!ui_text::Transient("Data unlocked"));
  assert(!ui_text::Transient("Install from ADB complete (status: 0)."));
  assert(!ui_text::Transient(command_unlock::kSkippedText));

  Surface buffer(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buffer.get());
  char tmpl[] = "tests/custom/stale.XXXXXX";
  const std::string root = mkdtemp(tmpl);
  mkdir((root + "/proc").c_str(), 0755);
  mkdir((root + "/tmp").c_str(), 0755);
  ScreenRecoveryUI ui;
  ui.sys_root_ = root;
  ui.sideload_path_ = root + "/none";
  put(root + "/proc/uptime", "30.0 10.0\n");
  put(root + "/proc/mounts", "/dev/sda1 / ext4 rw 0 0\n");

  UnlockThenInstall(ui);
  MountsThenReady(ui, root);
  SideloadStartEnd(ui, root);
  int hits = 0;
  Sweep(&hits);
  printf("stale_text sweep: %d stale Print line(s)\n", hits);

  for (const char* f : { "/proc/uptime", "/proc/mounts", "/tmp/automount.status", "/sideload.progress" })
    unlink((root + f).c_str());
  rmdir((root + "/proc").c_str());
  rmdir((root + "/tmp").c_str());
  rmdir(root.c_str());
  return failures ? 1 : 0;
}
