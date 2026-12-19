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
