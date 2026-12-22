#pragma once

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <cerrno>
#include <cstdint>
#include <sys/stat.h>
#include <unistd.h>

#include <memory>
#include <string>
#include <vector>

// The explicit cache wipe formats the partition. Keep choices in RAM only for
// that operation. Never carry them across a factory reset via EraseVolume().
class WipeChoices {
 public:
  bool Save() {
    int fd = open(choice_store::kDir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return errno == ENOENT || errno == ENOTDIR || errno == ELOOP;
    return Collect(fd, choice_store::kDir, 0);
  }

  bool Restore() const {
    bool ok = true;
    for (const auto& entry : entries_) {
      if (entry.directory) {
        if (mkdir(entry.path.c_str(), 0700) != 0) return false;
      } else {
        ok &= choice_store::WriteDurably(entry.path, entry.data);
      }
    }
    return ok;
  }

 private:
  struct Entry {
    std::string path;
    bool directory;
    std::string data;
  };
  std::vector<Entry> entries_;
  size_t remaining_ = 64 << 20;

  // Take ownership of fd. Reject oversized snapshots before formatting,
  // skip non-files and never traverse symlinks or open blocking FIFOs.
  bool Collect(int fd, const std::string& path, unsigned depth) {
    std::unique_ptr<DIR, int (*)(DIR*)> dir(fdopendir(fd), closedir);
    if (!dir) {
      close(fd);
      return false;
    }
    if (depth > 16 || entries_.size() >= 4096) return false;
    entries_.push_back({ path, true, {} });
    for (;;) {
      errno = 0;
      auto* item = readdir(dir.get());
      if (!item) return errno == 0;
      std::string name(item->d_name);
      if (name == "." || name == "..") continue;
      struct stat st;
      if (fstatat(fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW)) return false;
      if (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode)) continue;
      std::string child = path + "/" + name;
      if (child.size() >= PATH_MAX || entries_.size() >= 4096) return false;
      int flags = O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK;
      if (S_ISDIR(st.st_mode)) flags |= O_DIRECTORY;
      int next = openat(fd, name.c_str(), flags);
      if (next < 0) return false;
      if (S_ISDIR(st.st_mode)) {
        if (!Collect(next, child, depth + 1)) return false;
      } else {
        bool ok = Read(next, child);
        close(next);
        if (!ok) return false;
      }
    }
  }

  bool Read(int fd, const std::string& path) {
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        static_cast<uint64_t>(st.st_size) > remaining_) return false;
    remaining_ -= st.st_size;
    entries_.push_back({ path, false, std::string(st.st_size, '\0') });
    auto& data = entries_.back().data;
    size_t pos = 0;
    while (pos < data.size()) {
      ssize_t n = TEMP_FAILURE_RETRY(read(fd, data.data() + pos, data.size() - pos));
      if (n <= 0) return false;
      pos += n;
    }
    char extra;
    return TEMP_FAILURE_RETRY(read(fd, &extra, 1)) == 0;
  }
};
