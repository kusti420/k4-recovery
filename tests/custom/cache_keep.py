"""Run WipeCache against a disposable filesystem, replacing the block formatter."""
from pathlib import Path
import tempfile
import sys
import subprocess

root = Path(__file__).resolve().parents[2]
src = (root / "install/wipe_data.cpp").read_text()
if "--base" in sys.argv:
    src = subprocess.check_output(["git", "show", "05d4ac2b:install/wipe_data.cpp"], cwd=root, text=True)
body = src[src.index("bool WipeCache("):src.index("bool WipeData(")]
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    header = root / "recovery_ui/include/recovery_ui/choice_store.h"
    code = header.read_text() if header.exists() else 'namespace choice_store { constexpr char kDir[] = "/cache/k4recovery"; }'
    if code.count('"/cache/k4recovery"') != 1:
        raise ValueError("unexpected recovery directory")
    (path / "choice_store.h").write_text(code.replace('"/cache/', '"cache/'))
    test = path / "test.cpp"
    test.write_text(r'''
#include <cassert>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>
namespace fs = std::filesystem;
#include "choice_store.h"
struct RecoveryUI {
  enum class OperationKind { kWipe };
  enum { ERASING, INDETERMINATE };
  void Print(const char*, ...) {}
  void BeginOperation(OperationKind, const char*) {}
  void SetBackground(int) {}
  void SetProgressType(int) {}
  void EndOperation(bool, const char*) {}
};
const char* volume_for_mount_point(const char* v) { return v; }
bool mounted = true;
int ensure_path_mounted(const char*) { return mounted ? 0 : -1; }
constexpr char CACHE_ROOT[] = "/cache";
bool EraseVolume(const char*, RecoveryUI*, std::string_view) {
  fs::remove_all("cache");
  fs::create_directory("cache");
  return true;
}
''' + ('#include "wipe_choices.h"\n' if 'wipe_choices.h' in src else '') + body + r'''
int main() {
  RecoveryUI ui;
  auto wipe = [&] { return WipeCache(&ui, nullptr, ""); };
  const fs::path dir(choice_store::kDir);
  assert(dir == "cache/k4recovery");
  fs::create_directories(dir / "themes/t/assets");
  std::ofstream("cache/junk") << "remove";
  std::ofstream("external") << "outside";
  fs::create_symlink("../../external", dir / "link");
  fs::create_directory_symlink("../../", dir / "themes/link");
  std::ofstream(dir / "theme") << "saved";
  std::ofstream(dir / "themes/t/assets/image") << std::string("a\0b", 3);
  std::ofstream(dir / "themes/t/assets/image.tmp") << "keep";
  std::string longest(255, 'f');
  std::ofstream(dir / "themes/t/assets" / longest) << "long";
  assert(!WipeCache(&ui, [] { return false; }, ""));
  assert(fs::exists("cache/junk"));
  assert(wipe());
  assert(!fs::exists("cache/junk"));
  std::string text;
  assert((std::ifstream(dir / "theme") >> text) && text == "saved");
  assert((std::ifstream(dir / "themes/t/assets/image") >> text) && text == std::string("a\0b", 3));
  assert((std::ifstream(dir / "themes/t/assets/image.tmp") >> text) && text == "keep");
  assert((std::ifstream(dir / "themes/t/assets" / longest) >> text) && text == "long");
  struct stat st;
  assert(stat((dir / "theme").c_str(), &st) == 0 && (st.st_mode & 0777) == 0600);
  assert(stat(dir.c_str(), &st) == 0 && (st.st_mode & 0777) == 0700);
  assert(!fs::exists(dir / "link") && !fs::exists(dir / "themes/link"));
  std::ofstream(dir / "themes/large").seekp(64 << 20).put('x');
  assert(!wipe() && fs::exists(dir / "theme"));
  fs::remove_all(dir);
  assert(wipe() && !fs::exists(dir));
  mounted = false;
  std::ofstream("cache/junk") << "wipe";
  assert(wipe() && !fs::exists("cache/junk"));
}
''')
    subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", root / "install",
                    test, "-o", path / "test"], check=True)
    subprocess.run([path / "test"], cwd=path, check=True, timeout=10)
print("WipeCache cancel, format, saved theme, nested binary, max names, .tmp sibling, permissions, skipped links, oversize, empty and unmounted passed")
