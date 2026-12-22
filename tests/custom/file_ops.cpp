#define CUSTOM_FILES_HOST_TEST
#include <cassert>
#include <cstdlib>

#include "../../recovery_ui/custom_file_ops.h"
#include "../../recovery_ui/custom_keyboard.h"
using namespace file_ops;
static void Put(int fd, const char* name, const std::string& text) {
  int f = openat(fd, name, O_WRONLY | O_CREAT | O_EXCL, 0640);
  // Set the fixture mode explicitly even when the job inherits umask 077.
  assert(f >= 0 && fchmod(f, 0640) == 0);
  assert(f >= 0 && write(f, text.data(), text.size()) == ssize_t(text.size()));
  close(f);
}
static bool Exists(int fd, const std::string& n) {
  struct stat st{};
  return fstatat(fd, n.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0;
}
int main() {
  for (auto bad : {"", ".", "..", "a/b"}) assert(!ValidName(bad));
  assert(!ValidName(std::string("a\0b", 3)) && ValidName("ok.zip"));
  char tmpl[] = "/tmp/file_ops.XXXXXX";
  assert(mkdtemp(tmpl));
  int root = open(tmpl, kDir);
  // Outside folder that a symlink points at: must survive every delete.
  assert(MakeDir(root, "outside").empty());
  int outside = openat(root, "outside", kDir);
  Put(outside, "keep", "precious");
  assert(MakeDir(root, "a").empty());
  assert(!MakeDir(root, "a").empty());
  assert(!MakeDir(root, "..").empty());
  int a = openat(root, "a", kDir);
  Put(a, "one", std::string(300000, 'x'));
  assert(MakeDir(a, "sub").empty());
  int sub = openat(a, "sub", kDir);
  Put(sub, "two", "22");
  assert(symlinkat("../../outside", sub, "link") == 0);
  // Rename: no overwrite, no path tricks.
  Put(root, "f", "f");
  assert(!Rename(root, "f", "a").empty());
  Put(root, "h", "h");
  assert(!Rename(root, "f", "h").empty() && Exists(root, "f"));
  assert(unlinkat(root, "h", 0) == 0);
  assert(!Rename(root, "f", "../f").empty());
  assert(Rename(root, "f", "g").empty() && Exists(root, "g") && !Exists(root, "f"));
  // Size and properties.
  uint64_t count = 0;
  assert(TreeSize(root, "a", &count) == 300002 && count == 5);
  auto props = Properties(a, "one");
  assert(props[1] == "Size 300000 bytes" && props[2] == "Mode -rw-r----- 0640");
  // Copy with progress, then refuse to overwrite and to copy into itself.
  assert(MakeDir(root, "dst").empty());
  int dst = openat(root, "dst", kDir);
  uint64_t done = 0, last = 0;
  assert(CopyTree(root, dst, "a", &done, [&](uint64_t d) { assert(d >= last); last = d; }).empty());
  assert(done == 300002 && last == done);
  assert(TreeSize(dst, "a") == 300002);
  char target[64] = {};
  assert(readlinkat(dst, "a/sub/link", target, sizeof(target)) > 0 &&
         std::string(target) == "../../outside");
  done = 0;
  assert(!CopyTree(root, dst, "a", &done, [](uint64_t) {}).empty());
  assert(CopyTree(root, sub, "a", &done, [](uint64_t) {}) == "Cannot copy a folder into itself");
  // Move on the same filesystem.
  done = 0;
  assert(MoveTree(root, dst, "g", &done, [](uint64_t) {}).empty() && Exists(dst, "g"));
  // Folder delete does not follow the symlink.
  assert(RemoveTree(dst, "a").empty() && !Exists(dst, "a"));
  assert(RemoveTree(root, "a").empty());
  assert(Exists(outside, "keep"));
  // Selection.
  Selection s{{"x", "y", "z"}, {false, false, false}};
  s.Toggle(0); s.Toggle(2); s.Toggle(2); s.Toggle(9);
  assert(s.Chosen() == std::vector<std::string>{"x"});
  // Keyboard: scripted menu answers.
  std::vector<size_t> answers;
  size_t at = 0;
  auto choose = [&](const std::vector<std::string>&, const std::vector<std::string>&, size_t) {
    return answers.at(at++);
  };
  using namespace custom_keyboard;
  // "l", "s", Space, "-", Capitals, "A", Delete last, Done -> "ls -"
  answers = {kFixedCount + 1, 3, kFixedCount + 2, 1, kSpace, kFixedCount + 4, 2,
             kShift, kFixedCount, 1, kBackspace, kDone};
  std::string text;
  assert(Edit(choose, "t", &text) && text == "ls -");
  answers = {kFixedCount, 1, kCancel};
  at = 0;
  assert(!Edit(choose, "t", &text) && text == "ls -");
  answers = {kFixedCount, 0, size_t(-1)};
  at = 0;
  assert(!Edit(choose, "t", &text));
  assert(system((std::string("rm -rf ") + tmpl).c_str()) == 0);
  // A mounted filesystem below the folder is neither deleted nor walked
  // (/proc: as a normal user every unlink there fails anyway).
  if (geteuid() != 0) {
    int slash = open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    assert(RemoveTree(slash, "proc") == "proc is a mount point: unmount it first");
    uint64_t entries = 0;
    assert(TreeSize(slash, "proc", &entries) == 0 && entries == 1);
    close(slash);
  }
}
