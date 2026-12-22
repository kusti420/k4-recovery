#pragma once

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace choice_store {
// Android removes all non-log entries from /cache/recovery at boot.
inline constexpr char kDir[] = "/cache/k4recovery";
inline constexpr char kTheme[] = "/cache/k4recovery/theme";
inline constexpr char kThemes[] = "/cache/k4recovery/themes";

inline bool Directory(const std::string& path) {
  struct stat st;
  return lstat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

inline bool Ensure(const std::string& root = "") {
  if (root.empty()) {
    struct stat cache, system;
    if (stat("/cache", &cache) || stat("/", &system) || cache.st_dev == system.st_dev) return false;
  }
  const std::string dir = root + kDir;
  if (mkdir(dir.c_str(), 0700) == 0) return true;
  return errno == EEXIST && Directory(dir);
}

// Temporary file, fsync, rename, fsync of the directory: a cut power leaves
// either the old file or the new one, never an empty or torn one.
inline bool WriteDurably(const std::string& path, const std::string& text) {
  const size_t slash = path.rfind('/');
  const std::string dir = slash == std::string::npos ? "." : slash == 0 ? "/" : path.substr(0, slash);
  std::string tmp = dir + "/.k4.XXXXXX";
  const int fd = mkostemp(tmp.data(), O_CLOEXEC);
  if (fd < 0) return false;
  bool ok = true;
  for (size_t done = 0; ok && done < text.size();) {
    const ssize_t n = write(fd, text.data() + done, text.size() - done);
    if (n < 0 && errno == EINTR) continue;
    ok = n > 0;
    if (ok) done += static_cast<size_t>(n);
  }
  ok = fsync(fd) == 0 && ok;
  ok = close(fd) == 0 && ok;
  if (!ok || rename(tmp.c_str(), path.c_str()) != 0) {
    unlink(tmp.c_str());
    return false;
  }
  const int dfd = open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (dfd < 0) return false;
  ok = fsync(dfd) == 0;
  close(dfd);
  return ok;
}

// Both directories live on the same filesystem. Move only known entries,
// never commands or logs. A restart can resume a partially migrated set.
inline void Move(const std::string& from, const std::string& to, bool directory) {
  struct stat st;
  if (lstat(from.c_str(), &st) || !(directory ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode))) return;
  if (lstat(to.c_str(), &st) == 0 || errno != ENOENT) return;
  if (rename(from.c_str(), to.c_str()) == 0) chmod(to.c_str(), directory ? 0700 : 0600);
}

inline void Prepare(const std::string& root = "") {
  const std::string old = root + "/cache/recovery", dir = root + kDir;
  if (!Ensure(root) || !Directory(old)) return;
  for (const char* name : { "/theme", "/settings", "/timezone", "/clock_offset" })
    Move(old + name, dir + name, false);
  const std::string themes = old + "/themes", dest = root + kThemes;
  if (!Directory(themes)) return;
  Move(themes, dest, true);
  if (!Directory(dest)) return;
  if (DIR* d = opendir(themes.c_str())) {
    while (auto* entry = readdir(d)) {
      const std::string name = entry->d_name;
      if (name != "." && name != "..") Move(themes + "/" + name, dest + "/" + name, true);
    }
    closedir(d);
  }
}
}  // namespace choice_store
