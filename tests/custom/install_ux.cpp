// Install picker, image confirm, result and sideload pages (words and decisions).
#include <cassert>
#include <sys/time.h>
#include "recovery_ui/install_ux.h"
using namespace install_ux;
static void touch(const std::string& p, time_t t, bool dir = false) {
  if (dir) assert(mkdir(p.c_str(), 0700) == 0);
  else { int f = open(p.c_str(), O_CREAT | O_WRONLY, 0600); assert(f >= 0); close(f); }
  struct timeval tv[2] = { { t, 0 }, { t, 0 } };
  assert(utimes(p.c_str(), tv) == 0);
}
struct Script {
  Script(std::vector<std::string> s) : steps(std::move(s)) {}
  std::vector<std::string> steps;  // item text to pick, or "BACK"
  size_t next = 0;
  std::vector<std::vector<std::string>> headers, items;
  size_t operator()(const std::vector<std::string>& h, const std::vector<std::string>& it, size_t) {
    headers.push_back(h); items.push_back(it);
    assert(next < steps.size());
    const auto& w = steps[next++];
    if (w == "BACK") return kBack;
    for (size_t i = 0; i < it.size(); i++) if (it[i] == w) return i;
    fprintf(stderr, "no row %s\n", w.c_str());
    assert(false);
    return 0;
  }
};
int main() {
  assert(Join("/", "sdcard") == "/sdcard" && Join("/sdcard/", "a/") == "/sdcard/a");
  assert(Parent("/sdcard/Download") == "/sdcard" && Parent("/sdcard") == "/");
  char root[] = "tests/custom/fixture-XXXXXX";
  assert(mkdtemp(root));
  std::string r = root;
  std::string long_name = "lineage-23.0-20261219-UNOFFICIAL-a52sxq-signed-with-a-long-tail.zip";
  touch(r + "/zdir", 100, true);
  touch(r + "/Adir", 100, true);
  touch(r + "/old.zip", 1000);
  touch(r + "/" + long_name, 3000);
  touch(r + "/boot.img", 2000);
  touch(r + "/notes.txt", 4000);
  touch(r + "/zdir/inner.zip", 10);
  // Folders first, then packages newest first; other files hidden.
  auto l = List(r, true);
  assert(l.size() == 5 && l[0].name == "Adir" && l[1].name == "zdir");
  assert(l[2].name == long_name && l[3].name == "boot.img" && l[4].name == "old.zip");
  assert(List(r, false).size() == 4);  // no images for a zip-only picker
  // Packages are tagged; long names keep start and end.
  assert(Label(l[3]) == "[IMG] boot.img" && Label(l[0]) == "Adir/");
  auto lab = Label(l[2]);
  assert(lab.size() <= 44 && lab.find("[ZIP] lineage") == 0 && lab.find("tail.zip") != std::string::npos);
  // Start: first readable candidate; "/" when none.
  assert(StartDir({ r + "/missing", r + "/zdir" }) == r + "/zdir");
  assert(StartDir({ "", r + "/missing" }) == "/");
  // Back inside a folder goes up one; Back at the top leaves.
  Script s{ { "zdir/", "BACK", "BACK" } };
  auto c = Browse(r, {}, true, std::ref(s), "t");
  assert(c.kind == Choice::kLeave && s.next == 3);
  assert(s.headers[1][1] == r + "/zdir" && s.items[1][0] == ".. (up one folder)");
  assert(s.items[0][0] == "Close");
  // Shortcut to another volume, pick a file, the confirm shows the full name.
  Script p{ { "> Other", "[ZIP] inner.zip", "Install" } };
  c = Browse(r, { { "Other", r + "/zdir" } }, true, std::ref(p), "t");
  assert(c.kind == Choice::kFile && c.path == r + "/zdir/inner.zip");
  Script q{ { lab, "Install" } };
  c = Browse(r, {}, true, std::ref(q), "t");
  assert(c.path == r + "/" + long_name);
  assert(q.headers[1][1] == long_name);  // full name on the confirm page
  // Cancel on the confirm stays in the folder.
  Script k{ { "[IMG] boot.img", "Cancel", "Close" } };
  c = Browse(r, {}, true, std::ref(k), "t");
  assert(c.kind == Choice::kLeave && k.items[1][1] == "Choose partition");
  // Started in a sub-folder (Download, the last folder): ".." still reaches the
  // volume root, and Back leaves only there.
  Script d{ { "BACK", "BACK" } };
  c = Browse(r + "/zdir", { { "Internal storage", r } }, true, std::ref(d), "t");
  assert(c.kind == Choice::kLeave && d.next == 2 && d.headers[1][1] == r && d.items[1][0] == "Close");
  // Image: the second confirm names the partition and the consequence.
  ImageTarget t{ "Boot", "/dev/x", "This replaces the kernel." };
  auto h = ImageConfirmHeaders("/sdcard/boot.img", t);
  assert(h[0] == "Write boot.img to the BOOT partition?" && h[1] == t.effect);
  for (auto n : { "zdir/inner.zip", "old.zip", "boot.img", "notes.txt" }) unlink((r + "/" + n).c_str());
  unlink((r + "/" + long_name).c_str());
  rmdir((r + "/zdir").c_str());
  rmdir((r + "/Adir").c_str());
  assert(rmdir(root) == 0);
}
// Result page (separate so the picker part above reads on its own).
static int result_checks = [] {
  using namespace install_ux;
  std::string log =
      "[    1.000] Installing update...\n"
      "[    2.000] E:Package is for product a52q but expected a52sxq\n"
      "[    2.100] E:Error in /sideload/package.zip (status 1)\n"
      "[    2.200] Install completed with status 1.\n";
  assert(AbortReason(log) == "Package is for product a52q but expected a52sxq");
  assert(AbortReason("E:Error in /x.zip (status 1)\n") == "Error in /x.zip (status 1)");
  assert(AbortReason("all good\n").empty());
  auto ok = ResultHeaders(Outcome::kSuccess, "");
  assert(ok[0] == "Installed" && ok.size() == 2);
  auto bad = ResultHeaders(Outcome::kFailed, AbortReason(log));
  assert(bad[0] == "Install failed" && bad.back() == "Reason: Package is for product a52q but expected a52sxq");
  for (const auto& h : bad) assert(h.find("status ") == std::string::npos);
  auto items = ResultItems();
  assert(items[kReboot] == "Reboot system" && items[kViewLog] == "View log" &&
         items[kSaveLog] == "Save log" && items[kResultBack] == "Back");
  // Save log: a new file with the same bytes; a missing directory is an error.
  char dir[] = "tests/custom/fixture-XXXXXX";
  assert(mkdtemp(dir));
  std::string src = std::string(dir) + "/recovery.log";
  int f = open(src.c_str(), O_CREAT | O_WRONLY, 0600);
  assert(f >= 0 && write(f, log.data(), log.size()) == (ssize_t)log.size() && close(f) == 0);
  std::string err;
  auto saved = SaveLog(src, dir, 86400, &err);
  assert(!saved.empty() && ReadAll(saved) == log);
  assert(SaveLog(src, dir, 86400, &err).empty() && !err.empty());  // never overwrites
  assert(SaveLog(src, std::string(dir) + "/none", 86400, &err).empty());
  unlink(saved.c_str());
  unlink(src.c_str());
  assert(rmdir(dir) == 0);
  return 0;
}();
// Sideload page and what follows a round.
static int sideload_checks = [] {
  using namespace install_ux;
  auto h = SideloadHeaders(Link::kConnected);
  assert(h[0] == "ADB sideload" && h[1].rfind("1. ", 0) == 0 && h[2].rfind("2. ", 0) == 0 &&
         h[3].find("adb sideload") != std::string::npos);
  assert(h.back().find("USB connected") != std::string::npos);
  assert(SideloadHeaders(Link::kNoCable).back().find("not connected") != std::string::npos);
  assert(SideloadHeaders(Link::kLost).back().find("Reconnect") != std::string::npos);
  Link link = Link::kUnknown;
  // Cable pulled mid-install: back to waiting, with a connection-lost line.
  assert(AfterSideload(false, true, false, false, false, &link) == Next::kWaitAgain && link == Link::kLost);
  // The PC never started sending: wait again.
  link = Link::kUnknown;
  assert(AfterSideload(false, true, true, true, false, &link) == Next::kWaitAgain && link == Link::kNotSent);
  // Done: installed, cancelled, or the package itself failed (result page).
  assert(AfterSideload(true, true, false, true, false, &link) == Next::kDone);
  assert(AfterSideload(false, false, false, false, true, &link) == Next::kDone);
  assert(AfterSideload(false, true, false, true, false, &link) == Next::kDone);
  // USB state from sysfs: android_usb, then configfs UDC, else unknown.
  char sys[] = "tests/custom/fixture-XXXXXX";
  assert(mkdtemp(sys));
  std::string s = sys;
  assert(UsbState(s) == -1 && LinkFor(-1) == Link::kUnknown);
  assert(mkdir((s + "/class").c_str(), 0700) == 0 && mkdir((s + "/class/udc").c_str(), 0700) == 0);
  assert(mkdir((s + "/class/udc/a600000.dwc3").c_str(), 0700) == 0);
  auto put = [](const std::string& p, const char* v) {
    int f = open(p.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0600);
    assert(f >= 0 && write(f, v, strlen(v)) == (ssize_t)strlen(v) && close(f) == 0);
  };
  std::string st = s + "/class/udc/a600000.dwc3/state";
  put(st, "not attached\n");
  assert(UsbState(s) == 0 && LinkFor(0) == Link::kNoCable);
  put(st, "configured\n");
  assert(UsbState(s) == 1 && LinkFor(1) == Link::kConnected);
  unlink(st.c_str());
  rmdir((s + "/class/udc/a600000.dwc3").c_str());
  rmdir((s + "/class/udc").c_str());
  rmdir((s + "/class").c_str());
  assert(rmdir(sys) == 0);
  return 0;
}();
