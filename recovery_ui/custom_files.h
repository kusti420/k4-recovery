#pragma once
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#ifndef CUSTOM_FILES_HOST_TEST
#include "recovery_ui/device.h"
#include "recovery_ui/custom_file_ops.h"
#else
namespace file_ops {  // host stand-in; the real page is tested in file_ops.cpp
struct Page {
  template <typename D> explicit Page(D*) {}
  std::string FolderMenu(int, const std::string&) { return "folder"; }
  std::string EntryMenu(int, const std::string&, const std::string&) { return "entry"; }
};
}  // namespace file_ops
#endif

namespace custom_files {
struct Directory {
  explicit Directory(int value) : fd(value) {}
  Directory(const Directory&) = delete;
  Directory& operator=(const Directory&) = delete;
  ~Directory() {
    if (fd >= 0) close(fd);
  }
  int fd;
};
struct Entry {
  std::string name;
  bool directory;
};

constexpr int kOpenDir = O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW;

inline std::vector<Entry> List(int fd) {
  std::vector<Entry> entries;
  int copy = openat(fd, ".", kOpenDir);
  if (copy < 0) return entries;
  DIR* dir = fdopendir(copy);
  if (!dir) {
    close(copy);
    return entries;
  }
  while (auto* de = readdir(dir)) {
    std::string name = de->d_name;
    if (name == "." || name == "..") continue;
    struct stat st{};
    if (fstatat(fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) continue;
    if (S_ISDIR(st.st_mode) || S_ISREG(st.st_mode))
      entries.push_back({ name, S_ISDIR(st.st_mode) });
  }
  closedir(dir);
  std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
    return a.directory != b.directory ? a.directory : a.name < b.name;
  });
  return entries;
}

inline std::string Remove(int fd, const std::string& name) {
  struct stat st{};
  if (name.find('/') != std::string::npos ||
      fstatat(fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISREG(st.st_mode))
    return "Not a regular file";
  if (unlinkat(fd, name.c_str(), 0) != 0) return strerror(errno);
  if (fsync(fd) != 0) return "Removed, directory sync failed";
  return {};
}

// Never overwrite an existing destination. For a cross-volume move keep the
// source until both the output and its directory entry have been synced.
inline std::string Transfer(int from, int to, const std::string& name, bool move) {
  if (name.find('/') != std::string::npos) return "Invalid name";
  Directory src(openat(from, name.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
  if (src.fd < 0) return strerror(errno);
  struct stat before{};
  if (fstat(src.fd, &before) != 0 || !S_ISREG(before.st_mode)) return "Not a regular file";
  Directory dst(openat(to, name.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600));
  if (dst.fd < 0) return strerror(errno);
  auto fail = [&]() -> std::string {
    if (unlinkat(to, name.c_str(), 0) != 0) return "Copy failed, partial file remains";
    return "Copy failed, source retained";
  };
  std::vector<char> buffer(128 * 1024);
  off_t total = 0;
  for (;;) {
    ssize_t n = read(src.fd, buffer.data(), buffer.size());
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) return fail();
    if (!n) break;
    if (n > before.st_size - total) return fail();
    for (ssize_t i = 0; i < n;) {
      ssize_t wrote = write(dst.fd, buffer.data() + i, n - i);
      if (wrote < 0 && errno == EINTR) continue;
      if (wrote <= 0) return fail();
      i += wrote;
    }
    total += n;
  }
  if (total != before.st_size || fsync(dst.fd) != 0 || fsync(to) != 0) return fail();
  int result = close(dst.fd);
  dst.fd = -1;
  if (result != 0) return fail();
  struct stat after{};
  if (fstatat(from, name.c_str(), &after, AT_SYMLINK_NOFOLLOW) != 0 ||
      after.st_dev != before.st_dev || after.st_ino != before.st_ino || after.st_size != total ||
      after.st_mtim.tv_sec != before.st_mtim.tv_sec ||
      after.st_mtim.tv_nsec != before.st_mtim.tv_nsec)
    return fail();
  return move ? Remove(from, name) : std::string{};
}

struct Place {
  std::string label;
  std::string path;
};

inline std::string Slash(const std::string& path) {
  return path.empty() || path.back() != '/' ? path + "/" : path;
}

// Back (key or the ".." row) goes up one folder and leaves only at the top.
// 'places' are volume shortcuts (internal storage, SD card, root) shown at the top.
inline void Browse(Device* device, int source = -1, const std::string& file = "", bool move = false,
                   const char* root = "/", const std::vector<Place>& places = {}) {
  auto choose = [&](const std::vector<std::string>& header, const std::vector<std::string>& items) {
    return device->GetUI()->ShowMenu(header, items, 0, true, [device](int key, bool visible) {
      return device->HandleMenuKey(key, visible);
    });
  };
  std::vector<std::unique_ptr<Directory>> stack;
  stack.push_back(std::make_unique<Directory>(open(root, kOpenDir)));
  std::vector<std::string> paths{ Slash(root) };
  std::string status;
  for (;;) {
    int fd = stack.back()->fd;
    auto entries = List(fd);
    if (source >= 0)
      entries.erase(std::remove_if(entries.begin(), entries.end(),
                                   [](const Entry& e) { return !e.directory; }),
                    entries.end());
    std::vector<std::string> items{ stack.size() == 1 ? "Close" : ".." };
    if (source >= 0) items.push_back(move ? "Move here" : "Copy here");
    else items.push_back("Folder actions");
    size_t first_place = items.size();
    for (const auto& p : places) items.push_back("> " + p.label);
    size_t offset = items.size();
    for (const auto& e : entries) items.push_back(e.name + (e.directory ? "/" : ""));
    auto index =
        choose({ source >= 0 ? "Destination for " + file : "Files", paths.back(), status }, items);
    status.clear();
    if (index == static_cast<size_t>(Device::kGoBack)) index = 0;
    if (index >= items.size()) return;
    if (index == 0) {
      if (stack.size() == 1) return;
      stack.pop_back();
      paths.pop_back();
      continue;
    }
    if (index >= first_place && index < offset) {
      const auto& p = places[index - first_place];
      int fd2 = open(p.path.c_str(), kOpenDir);
      if (fd2 < 0) {
        status = p.label + ": " + strerror(errno);
        continue;
      }
      stack.clear();
      stack.push_back(std::make_unique<Directory>(fd2));
      paths.assign(1, Slash(p.path));
      continue;
    }
    if (index < offset && source < 0) {
      status = file_ops::Page(device).FolderMenu(fd, paths.back());
      continue;
    }
    if (index < offset) {
      std::string op = move ? "Move" : "Copy";
      if (choose({ op + " " + file, "To " + paths.back() }, { "Cancel", op }) != 1) continue;
      status = Transfer(source, fd, file, move);
      if (status.empty()) {
        choose({ op + " complete" }, { "OK" });
        return;
      }
      continue;
    }
    const auto& e = entries[index - offset];
    if (e.directory) {
      int child = openat(fd, e.name.c_str(), kOpenDir);
      if (child < 0) {
        status = strerror(errno);
        continue;
      }
      stack.push_back(std::make_unique<Directory>(child));
      paths.push_back(paths.back() + e.name + "/");
      continue;
    }
    auto action = choose({ paths.back(), e.name }, { "Cancel", "Copy", "Move", "Delete", "Rename or details" });
    if (action == 4) status = file_ops::Page(device).EntryMenu(fd, paths.back(), e.name);
    if (action == 1 || action == 2) Browse(device, fd, e.name, action == 2, root, places);
    if (action == 3 &&
        choose({ "Delete file?", paths.back(), e.name }, { "Cancel", "Delete" }) == 1) {
      status = Remove(fd, e.name);
      if (status.empty()) status = "Deleted";
    }
  }
}
}  // namespace custom_files
// Opens at 'start' (internal storage when it is there) with volume shortcuts.
inline void CustomFiles(Device* device, const std::string& start = "/",
                        const std::vector<custom_files::Place>& places = {}) {
  custom_files::Browse(device, -1, "", false, start.c_str(), places);
}
