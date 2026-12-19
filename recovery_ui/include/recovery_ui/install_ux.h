#pragma once
// Install, sideload and result pages: the words and the decisions, kept free of
// Android headers so the host tests can check them. Drawing stays with the
// shared menu page (ShowMenu), which already follows the active theme.
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <functional>
#include <string>
#include <vector>

namespace install_ux {

inline bool EndsWithNoCase(const std::string& s, const char* suffix) {
  size_t n = strlen(suffix);
  if (s.size() < n) return false;
  for (size_t i = 0; i < n; i++)
    if (tolower(static_cast<unsigned char>(s[s.size() - n + i])) !=
        tolower(static_cast<unsigned char>(suffix[i])))
      return false;
  return true;
}

// "/" + "sdcard" is "/sdcard", never "//sdcard".
inline std::string Join(const std::string& dir, const std::string& name) {
  std::string d = dir;
  while (d.size() > 1 && d.back() == '/') d.pop_back();
  std::string n = name;
  while (!n.empty() && n.back() == '/') n.pop_back();
  if (d.empty() || d == "/") return "/" + n;
  return d + "/" + n;
}

inline std::string Parent(const std::string& path) {
  std::string p = path;
  while (p.size() > 1 && p.back() == '/') p.pop_back();
  auto slash = p.rfind('/');
  if (slash == std::string::npos || slash == 0) return "/";
  return p.substr(0, slash);
}

// Internal storage first, then the SD card. The first that is a readable
// directory wins; "/" only when nothing else is there.
inline std::string StartDir(const std::vector<std::string>& candidates) {
  for (const auto& c : candidates) {
    struct stat st{};
    if (!c.empty() && stat(c.c_str(), &st) == 0 && S_ISDIR(st.st_mode) &&
        access(c.c_str(), R_OK | X_OK) == 0)
      return c;
  }
  return "/";
}

struct Pick {
  std::string name;
  bool directory = false;
  time_t mtime = 0;
  off_t size = 0;
};

inline bool Installable(const std::string& name, bool images) {
  return EndsWithNoCase(name, ".zip") || EndsWithNoCase(name, ".map") ||
         (images && EndsWithNoCase(name, ".img"));
}

// Folders first by name (case-insensitive), then installable files newest first.
inline std::vector<Pick> List(const std::string& path, bool images) {
  std::vector<Pick> out;
  DIR* dir = opendir(path.c_str());
  if (!dir) return out;
  while (auto* de = readdir(dir)) {
    std::string name = de->d_name;
    if (name == "." || name == "..") continue;
    struct stat st{};
    if (stat(Join(path, name).c_str(), &st) != 0) continue;
    if (S_ISDIR(st.st_mode))
      out.push_back({ name, true, st.st_mtime, 0 });
    else if (S_ISREG(st.st_mode) && Installable(name, images))
      out.push_back({ name, false, st.st_mtime, st.st_size });
  }
  closedir(dir);
  auto lower = [](std::string s) {
    for (auto& c : s) c = tolower(static_cast<unsigned char>(c));
    return s;
  };
  std::sort(out.begin(), out.end(), [&](const Pick& a, const Pick& b) {
    if (a.directory != b.directory) return a.directory;
    if (!a.directory && a.mtime != b.mtime) return a.mtime > b.mtime;
    return lower(a.name) < lower(b.name);
  });
  return out;
}

// Long names keep their start and their end (the version and ".zip"), with
// "..." in the middle, so two similar zips stay apart on one row.
inline std::string Shorten(const std::string& name, size_t max = 38) {
  if (name.size() <= max || max < 12) return name;
  size_t tail = max / 2 - 1, head = max - tail - 3;
  return name.substr(0, head) + "..." + name.substr(name.size() - tail);
}

// Row text: folders end in "/", packages are tagged so they stand out from
// the folders around them.
inline std::string Label(const Pick& p) {
  if (p.directory) return Shorten(p.name) + "/";
  const char* tag = EndsWithNoCase(p.name, ".img") ? "[IMG] " : "[ZIP] ";
  if (EndsWithNoCase(p.name, ".map")) tag = "[MAP] ";
  return tag + Shorten(p.name);
}

inline std::string Size(off_t bytes) {
  char buf[32];
  if (bytes >= 1024LL * 1024 * 1024)
    snprintf(buf, sizeof(buf), "%.1f GB", bytes / (1024.0 * 1024 * 1024));
  else if (bytes >= 1024 * 1024)
    snprintf(buf, sizeof(buf), "%.1f MB", bytes / (1024.0 * 1024));
  else
    snprintf(buf, sizeof(buf), "%lld KB", static_cast<long long>((bytes + 1023) / 1024));
  return buf;
}

inline std::string Date(time_t t) {
  char buf[32];
  struct tm tm{};
  localtime_r(&t, &tm);
  strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tm);
  return buf;
}

struct Shortcut {
  std::string label;
  std::string path;
};

// Menu choice: a folder path to open (directory), a file to install, or leave.
struct Choice {
  enum Kind { kLeave, kHome, kFile } kind = kLeave;
  std::string path;
};

// One folder browser for every picker. Back (key or arrow) goes up one folder
// and leaves only at the top of the volume it started in. Shortcuts jump
// between volumes. 'show' returns the chosen index, or a negative value cast
// to size_t for back (-5), home (-6) and interrupted (anything else >= size).
using ShowFn = std::function<size_t(const std::vector<std::string>& headers,
                                    const std::vector<std::string>& items, size_t initial)>;
constexpr size_t kBack = static_cast<size_t>(-5);
constexpr size_t kHomeKey = static_cast<size_t>(-6);

inline Choice Browse(const std::string& start, const std::vector<Shortcut>& shortcuts,
                     bool images, const ShowFn& show, const std::string& title) {
  std::string top = start, path = start;
  size_t initial = 0;
  for (;;) {
    auto entries = List(path, images);
    bool at_top = path == top;
    std::vector<std::string> items{ at_top ? "Close" : ".. (up one folder)" };
    for (const auto& s : shortcuts) items.push_back("> " + s.label);
    size_t offset = items.size();
    for (const auto& e : entries) items.push_back(Label(e));
    std::vector<std::string> headers{ title, path };
    if (entries.empty()) headers.push_back("No zip or image files here");
    size_t chosen = show(headers, items, initial);
    initial = 0;
    if (chosen == kHomeKey) return { Choice::kHome, "" };
    if (chosen == kBack || chosen == 0) {
      if (at_top) return {};
      path = Parent(path);
      if (path.size() < top.size()) top = path;  // walked above via a shortcut
      continue;
    }
    if (chosen >= items.size()) return {};
    if (chosen < offset) {
      path = top = shortcuts[chosen - 1].path;
      continue;
    }
    const auto& e = entries[chosen - offset];
    if (e.directory) {
      path = Join(path, e.name);
      continue;
    }
    // Full name, size and date before anything is written.
    std::string file = Join(path, e.name);
    bool image = EndsWithNoCase(e.name, ".img");
    auto confirm = show({ image ? "Flash this image?" : "Install this zip?", e.name,
                          Size(e.size) + ", " + Date(e.mtime), path },
                        { "Cancel", image ? "Choose partition" : "Install" }, 0);
    if (confirm == 1) return { Choice::kFile, file };
    if (confirm == kHomeKey) return { Choice::kHome, "" };
    initial = chosen;
  }
}

// Second confirm for a .img: which partition, and what it costs.
struct ImageTarget {
  const char* label;   // "Boot"
  const char* device;  // block device
  const char* effect;  // what changes
};
inline std::vector<std::string> ImageConfirmHeaders(const std::string& file,
                                                    const ImageTarget& t) {
  std::string base = file.substr(file.rfind('/') + 1);
  std::string part = t.label;
  for (auto& c : part) c = toupper(static_cast<unsigned char>(c));
  return { "Write " + base + " to the " + part + " partition?", t.effect,
           "This cannot be undone. Do not power off while it writes." };
}

}  // namespace install_ux
