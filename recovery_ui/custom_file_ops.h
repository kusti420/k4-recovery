#pragma once
// File manager operations beyond custom_files.h: rename, new folder, folder
// delete, copy and move of files and folders with progress, properties, and a
// page that selects several entries. Symlinks are never followed.
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <functional>
#include <string>
#include <vector>

namespace file_ops {
constexpr int kDir = O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW;
using Progress = std::function<void(uint64_t bytes)>;

inline bool ValidName(const std::string& n) {
  return !n.empty() && n != "." && n != ".." && n.size() <= 255 &&
         n.find('/') == std::string::npos && n.find('\0') == std::string::npos;
}

inline std::vector<std::string> Names(int fd) {
  std::vector<std::string> out;
  int copy = openat(fd, ".", kDir);
  if (copy < 0) return out;
  DIR* d = fdopendir(copy);
  if (!d) {
    close(copy);
    return out;
  }
  while (auto* de = readdir(d)) {
    std::string n = de->d_name;
    if (n != "." && n != "..") out.push_back(n);
  }
  closedir(d);
  std::sort(out.begin(), out.end());
  return out;
}

inline std::string Rename(int fd, const std::string& from, const std::string& to) {
  if (!ValidName(from) || !ValidName(to)) return "Invalid name";
  // RENAME_NOREPLACE: a name that appears between a check and the rename is never overwritten.
  if (renameat2(fd, from.c_str(), fd, to.c_str(), RENAME_NOREPLACE) != 0)
    return errno == EEXIST ? "Name already exists" : strerror(errno);
  return fsync(fd) == 0 ? std::string{} : "Renamed, directory sync failed";
}

inline std::string MakeDir(int fd, const std::string& name) {
  if (!ValidName(name)) return "Invalid name";
  if (mkdirat(fd, name.c_str(), 0775) != 0) return strerror(errno);
  return fsync(fd) == 0 ? std::string{} : "Created, directory sync failed";
}

// A folder that is another filesystem's mount point (/data, /proc, a card).
inline bool OtherMount(int parent, const struct stat& st) {
  struct stat p{};
  return fstat(parent, &p) == 0 && p.st_dev != st.st_dev;
}

// Bytes and entries below name (symlinks count as themselves).
inline uint64_t TreeSize(int fd, const std::string& name, uint64_t* count = nullptr) {
  struct stat st{};
  if (fstatat(fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) return 0;
  if (count) ++*count;
  if (!S_ISDIR(st.st_mode)) return S_ISREG(st.st_mode) ? st.st_size : 0;
  if (OtherMount(fd, st)) return 0;  // /proc, /sys, a card below /storage: not walked
  int child = openat(fd, name.c_str(), kDir);
  if (child < 0) return 0;
  uint64_t total = 0;
  for (auto& n : Names(child)) total += TreeSize(child, n, count);
  close(child);
  return total;
}

// Deletes a file, symlink (not its target) or a whole folder.
inline std::string RemoveTree(int fd, const std::string& name) {
  if (!ValidName(name)) return "Invalid name";
  struct stat st{};
  if (fstatat(fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) return strerror(errno);
  if (S_ISDIR(st.st_mode)) {
    // Never descend into a mounted filesystem: deleting "data" in / would
    // empty the mounted /data.
    if (OtherMount(fd, st)) return name + " is a mount point: unmount it first";
    int child = openat(fd, name.c_str(), kDir);
    if (child < 0) return strerror(errno);
    std::string why;
    for (auto& n : Names(child))
      if (why.empty()) why = RemoveTree(child, n);
    close(child);
    if (!why.empty()) return why;
    if (unlinkat(fd, name.c_str(), AT_REMOVEDIR) != 0) return strerror(errno);
  } else if (unlinkat(fd, name.c_str(), 0) != 0) {
    return strerror(errno);
  }
  return {};
}

inline std::string CopyFile(int from, int to, const std::string& name, const struct stat& st,
                            uint64_t* done, const Progress& progress) {
  int src = openat(from, name.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  if (src < 0) return strerror(errno);
  int dst = openat(to, name.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
                   st.st_mode & 07777);
  if (dst < 0) {
    int e = errno;
    close(src);
    return name + ": " + strerror(e);
  }
  std::vector<char> buf(256 * 1024);
  off_t total = 0;
  bool ok = true;
  for (;;) {
    ssize_t n = read(src, buf.data(), buf.size());
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) {
      ok = n == 0;
      break;
    }
    for (ssize_t i = 0; ok && i < n;) {
      ssize_t w = write(dst, buf.data() + i, n - i);
      if (w < 0 && errno == EINTR) continue;
      if (w <= 0) ok = false;
      else i += w;
    }
    if (!ok) break;
    total += n;
    *done += n;
    progress(*done);
  }
  ok = ok && total == st.st_size && fsync(dst) == 0;
  if (close(dst) != 0) ok = false;
  close(src);
  if (!ok) {
    unlinkat(to, name.c_str(), 0);
    return name + ": copy failed";
  }
  return {};
}

// Copies name from one folder into another. Never overwrites; never copies a
// folder into itself. Symlinks are recreated, not followed.
inline std::string CopyTree(int from, int to, const std::string& name, uint64_t* done,
                            const Progress& progress) {
  if (!ValidName(name)) return "Invalid name";
  struct stat st{}, dst_dir{};
  if (fstatat(from, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) return strerror(errno);
  if (fstatat(to, name.c_str(), &dst_dir, AT_SYMLINK_NOFOLLOW) == 0) return name + " already exists";
  if (S_ISREG(st.st_mode)) return CopyFile(from, to, name, st, done, progress);
  if (S_ISLNK(st.st_mode)) {
    char target[4096];
    ssize_t n = readlinkat(from, name.c_str(), target, sizeof(target) - 1);
    if (n < 0) return strerror(errno);
    target[n] = 0;
    return symlinkat(target, to, name.c_str()) == 0 ? std::string{} : strerror(errno);
  }
  if (!S_ISDIR(st.st_mode)) return name + ": special file skipped";
  // The destination must not lie inside the source.
  for (int up = openat(to, ".", kDir); up >= 0;) {
    struct stat here{};
    fstat(up, &here);
    if (here.st_dev == st.st_dev && here.st_ino == st.st_ino) {
      close(up);
      return "Cannot copy a folder into itself";
    }
    int parent = openat(up, "..", kDir);
    struct stat p{};
    bool top = parent < 0 || (fstat(parent, &p) == 0 && p.st_ino == here.st_ino && p.st_dev == here.st_dev);
    close(up);
    if (top) {
      if (parent >= 0) close(parent);
      break;
    }
    up = parent;
  }
  int src = openat(from, name.c_str(), kDir);
  if (src < 0) return strerror(errno);
  if (mkdirat(to, name.c_str(), st.st_mode & 07777) != 0) {
    close(src);
    return strerror(errno);
  }
  int dst = openat(to, name.c_str(), kDir);
  std::string why = dst < 0 ? strerror(errno) : "";
  for (auto& n : Names(src))
    if (why.empty()) why = CopyTree(src, dst, n, done, progress);
  if (dst >= 0) {
    if (why.empty() && fsync(dst) != 0) why = "folder sync failed";
    close(dst);
  }
  close(src);
  return why;
}

// Move: a rename on the same filesystem, else copy everything and only then
// delete the source.
inline std::string MoveTree(int from, int to, const std::string& name, uint64_t* done,
                            const Progress& progress) {
  if (!ValidName(name)) return "Invalid name";
  struct stat st{};
  if (fstatat(to, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0) return name + " already exists";
  if (renameat(from, name.c_str(), to, name.c_str()) == 0) {
    *done += TreeSize(to, name);
    progress(*done);
    return fsync(to) == 0 && fsync(from) == 0 ? std::string{} : "Moved, directory sync failed";
  }
  if (errno != EXDEV) return strerror(errno);
  auto why = CopyTree(from, to, name, done, progress);
  if (!why.empty()) return why + " (source kept)";
  return RemoveTree(from, name);
}

inline std::string ModeString(mode_t m) {
  std::string s = S_ISDIR(m) ? "d" : S_ISLNK(m) ? "l" : "-";
  const char* r = "rwxrwxrwx";
  for (int i = 0; i < 9; i++) s += (m & (0400 >> i)) ? r[i] : '-';
  char oct[8];
  snprintf(oct, sizeof(oct), " %04o", unsigned(m & 07777));
  return s + oct;
}

inline std::vector<std::string> Properties(int fd, const std::string& name) {
  struct stat st{};
  if (fstatat(fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) return {strerror(errno)};
  uint64_t count = 0;
  uint64_t size = TreeSize(fd, name, &count);
  char line[96];
  std::vector<std::string> out{name};
  if (S_ISDIR(st.st_mode))
    snprintf(line, sizeof(line), "Size %llu bytes in %llu items", (unsigned long long)size,
             (unsigned long long)(count - 1));
  else
    snprintf(line, sizeof(line), "Size %llu bytes", (unsigned long long)size);
  out.push_back(line);
  out.push_back("Mode " + ModeString(st.st_mode));
  snprintf(line, sizeof(line), "Owner %u:%u", unsigned(st.st_uid), unsigned(st.st_gid));
  out.push_back(line);
  struct tm t{};
  localtime_r(&st.st_mtime, &t);
  char when[40];
  strftime(when, sizeof(when), "Modified %Y-%m-%d %H:%M", &t);
  out.push_back(when);
  return out;
}

// Selection state of the multi-select page.
struct Selection {
  std::vector<std::string> names;
  std::vector<bool> on;
  void Toggle(size_t i) { if (i < on.size()) on[i] = !on[i]; }
  std::vector<std::string> Chosen() const {
    std::vector<std::string> c;
    for (size_t i = 0; i < names.size(); i++)
      if (on[i]) c.push_back(names[i]);
    return c;
  }
};
}  // namespace file_ops

#ifndef CUSTOM_FILES_HOST_TEST
#include "recovery_ui/custom_keyboard.h"
#include "recovery_ui/device.h"

namespace file_ops {
class Page {
 public:
  explicit Page(Device* d) : device_(d), ui_(d->GetUI()) {}
  size_t Choose(const std::vector<std::string>& header, const std::vector<std::string>& items,
                size_t initial = 0) {
    return ui_->ShowMenu(header, items, initial, true, [this](int key, bool visible) {
      return device_->HandleMenuKey(key, visible);
    });
  }
  bool Confirm(const std::vector<std::string>& header, const std::string& yes) {
    return Choose(header, {"Cancel", yes}) == 1;
  }
  void Show(const std::vector<std::string>& lines) { Choose(lines, {"OK"}); }
  bool Text(const std::string& title, std::string* value) {
    return custom_keyboard::Edit(
        [this](const std::vector<std::string>& h, const std::vector<std::string>& i, size_t s) {
          return Choose(h, i, s);
        },
        title, value);
  }

  // Folder picker starting at "/". Returns an open fd or -1.
  int PickFolder(const std::string& title, std::string* shown) {
    std::vector<int> stack{open("/", kDir)};
    std::vector<std::string> paths{"/"};
    for (;;) {
      std::vector<std::string> dirs;
      for (auto& n : Names(stack.back())) {
        struct stat st{};
        if (fstatat(stack.back(), n.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0 && S_ISDIR(st.st_mode))
          dirs.push_back(n);
      }
      std::vector<std::string> items{stack.size() == 1 ? "Cancel" : "..", "Paste here"};
      for (auto& d : dirs) items.push_back(d + "/");
      size_t i = Choose({title, paths.back()}, items);
      if (i == 1) {
        int fd = stack.back();
        stack.pop_back();
        for (int f : stack) close(f);
        *shown = paths.back();
        return fd;
      }
      if (i == 0 && stack.size() > 1) {
        close(stack.back());
        stack.pop_back();
        paths.pop_back();
        continue;
      }
      if (i >= items.size() || i == 0) {
        for (int f : stack) close(f);
        return -1;
      }
      int child = openat(stack.back(), dirs[i - 2].c_str(), kDir);
      if (child < 0) continue;
      stack.push_back(child);
      paths.push_back(paths.back() + dirs[i - 2] + "/");
    }
  }

  std::string Transfer(int from, const std::vector<std::string>& names, bool move) {
    std::string where;
    int to = PickFolder(move ? "Move to" : "Copy to", &where);
    if (to < 0) return {};
    uint64_t total = 0, done = 0;
    for (auto& n : names) total += TreeSize(from, n);
    std::string what = names.size() == 1 ? names[0] : std::to_string(names.size()) + " items";
    if (!Confirm({std::string(move ? "Move " : "Copy ") + what, "To " + where,
                  std::to_string((total + 1048575) / 1048576) + " MB"},
                 move ? "Move" : "Copy")) {
      close(to);
      return {};
    }
    ui_->SetEnableReboot(false);
    ui_->BeginOperation(RecoveryUI::OperationKind::kTask, what);
    ui_->SetProgressType(RecoveryUI::DETERMINATE);
    ui_->ShowProgress(1, 0);
    std::string why;
    for (auto& n : names) {
      if (!why.empty()) break;
      ui_->Print("%s %s\n", move ? "Moving" : "Copying", n.c_str());
      auto p = [&](uint64_t d) { ui_->SetProgress(total ? float(d) / total : 1.f); };
      why = move ? MoveTree(from, to, n, &done, p) : CopyTree(from, to, n, &done, p);
    }
    ui_->EndOperation(why.empty(), why);
    ui_->SetProgressType(RecoveryUI::EMPTY);
    ui_->SetEnableReboot(true);
    close(to);
    return why.empty() ? std::string(move ? "Moved " : "Copied ") + what : why;
  }

  // One entry: rename, properties, folder delete.
  std::string EntryMenu(int fd, const std::string& path, const std::string& name) {
    size_t a = Choose({path, name}, {"Cancel", "Rename", "Properties", "Copy", "Move", "Delete"});
    if (a == 1) {
      std::string to = name;
      if (!Text("Rename " + name, &to) || to == name) return {};
      auto why = Rename(fd, name, to);
      return why.empty() ? "Renamed to " + to : why;
    }
    if (a == 2) Show(Properties(fd, name));
    if (a == 3 || a == 4) return Transfer(fd, {name}, a == 4);
    if (a == 5) return Delete(fd, path, {name});
    return {};
  }
  std::string Delete(int fd, const std::string& path, const std::vector<std::string>& names) {
    uint64_t count = 0;
    for (auto& n : names) TreeSize(fd, n, &count);
    std::string what = names.size() == 1 ? names[0] : std::to_string(names.size()) + " items";
    if (!Confirm({"Delete " + what + "?", path, std::to_string(count) + " files and folders",
                  "This cannot be undone."},
                 "Delete"))
      return {};
    for (auto& n : names) {
      auto why = RemoveTree(fd, n);
      if (!why.empty()) return n + ": " + why;
    }
    fsync(fd);
    return "Deleted " + what;
  }

  // Folder actions: new folder, select several.
  std::string FolderMenu(int fd, const std::string& path) {
    size_t a = Choose({"Folder", path}, {"Back", "New folder", "Select several", "Properties"});
    if (a == 1) {
      std::string name;
      if (!Text("New folder in " + path, &name)) return {};
      auto why = MakeDir(fd, name);
      return why.empty() ? "Created " + name : why;
    }
    if (a == 2) return Select(fd, path);
    if (a == 3) Show(Properties(fd, "."));
    return {};
  }

  std::string Select(int fd, const std::string& path) {
    Selection s{Names(fd), {}};
    s.on.assign(s.names.size(), false);
    size_t sel = 0;
    for (;;) {
      auto chosen = s.Chosen();
      std::vector<std::string> items{"Done", "Copy selected", "Move selected", "Delete selected",
                                     "Rename or details (one)", "Select all"};
      for (size_t i = 0; i < s.names.size(); i++)
        items.push_back(std::string(s.on[i] ? "[x] " : "[ ] ") + s.names[i]);
      sel = Choose({path, std::to_string(chosen.size()) + " selected"}, items, sel);
      if (sel == 0 || sel >= items.size()) return {};
      if (sel == 5) {
        bool all = chosen.size() != s.names.size();
        s.on.assign(s.names.size(), all);
        continue;
      }
      if (sel >= 6) {
        s.Toggle(sel - 6);
        continue;
      }
      if (chosen.empty()) continue;
      if (sel == 4) {
        if (chosen.size() == 1) return EntryMenu(fd, path, chosen[0]);
        continue;
      }
      if (sel == 3) return Delete(fd, path, chosen);
      return Transfer(fd, chosen, sel == 2);
    }
  }

 private:
  Device* device_;
  RecoveryUI* ui_;
};
}  // namespace file_ops
#endif
