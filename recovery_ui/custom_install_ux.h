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

}  // namespace install_ux
