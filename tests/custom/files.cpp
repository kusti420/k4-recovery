#include <cassert>
#include <functional>
#include <string>
#include <vector>
struct Device {
  static constexpr int kGoBack = -5;
  Device* GetUI() {
    return this;
  }
  int HandleMenuKey(int, bool) {
    return 0;
  }
  std::vector<std::string> steps;


  size_t next = 0;
  size_t ShowMenu(const std::vector<std::string>&, const std::vector<std::string>& items,
                  size_t initial, bool, std::function<int(int, bool)>) {
    assert(initial == 0 && next < steps.size());
    const auto& wanted = steps[next++];
    if (wanted == "BACK") return static_cast<size_t>(kGoBack);

    for (size_t i = 0; i < items.size(); i++)
      if (items[i] == wanted) return i;
    assert(false);
    return 0;
  }
};
#define CUSTOM_FILES_HOST_TEST
#include "../../recovery_ui/custom_files.h"
int main() {
  using namespace custom_files;
  char root[] = "tests/custom/fixture-XXXXXX";
  assert(mkdtemp(root));
  Directory src(open(root, O_DIRECTORY | O_RDONLY));
  assert(mkdirat(src.fd, "dest", 0700) == 0);
  Directory dst(openat(src.fd, "dest", O_DIRECTORY | O_RDONLY));
  int f = openat(src.fd, "test", O_CREAT | O_EXCL | O_WRONLY, 0600);
  assert(f >= 0 && write(f, "abc", 3) == 3 && close(f) == 0);
  assert(symlinkat("test", src.fd, "link") == 0);
  assert(List(src.fd).size() == 2);
  assert(!Transfer(src.fd, dst.fd, "link", false).empty());
  Device ui{ { "test", "Delete", "Cancel", "test", "Copy", "dest/", "Copy here", "Copy", "OK",
               "Close" } };
  Browse(&ui, -1, "", false, root);
  assert(ui.next == ui.steps.size());
  // Back inside a sub-folder goes up one folder, not out of the file manager.
  Device back{ { "dest/", "BACK", "Close" } };
  Browse(&back, -1, "", false, root);
  assert(back.next == back.steps.size());
  // A shortcut jumps to another volume; Back at its top leaves.
  std::string dest = std::string(root) + "/dest";
  Device jump{ { "> Dest", "BACK" } };
  Browse(&jump, -1, "", false, root, { { "Dest", dest } });
  assert(jump.next == jump.steps.size());
  assert(!Transfer(src.fd, dst.fd, "test", true).empty());
  assert(faccessat(src.fd, "test", F_OK, 0) == 0);
  assert(Remove(dst.fd, "test").empty());
  assert(Transfer(src.fd, dst.fd, "test", true).empty());
  assert(faccessat(src.fd, "test", F_OK, 0) < 0);
  f = openat(dst.fd, "test", O_RDONLY);
  char data[3];
  assert(read(f, data, 3) == 3 && std::string(data, 3) == "abc");
  close(f);
  assert(Remove(dst.fd, "test").empty());
  assert(unlinkat(src.fd, "link", 0) == 0);
  assert(unlinkat(src.fd, "dest", AT_REMOVEDIR) == 0);
  assert(rmdir(root) == 0);
}
