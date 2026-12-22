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
#include "text_utf8.h"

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
  return text_utf8::Head(name, head) + "..." + text_utf8::Tail(name, tail);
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
    snprintf(buf, sizeof(buf), "%.1f GiB", bytes / (1024.0 * 1024 * 1024));
  else if (bytes >= 1024 * 1024)
    snprintf(buf, sizeof(buf), "%.1f MiB", bytes / (1024.0 * 1024));
  else
    snprintf(buf, sizeof(buf), "%lld KiB", static_cast<long long>((bytes + 1023) / 1024));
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
  // The top is the root of the volume holding 'start' (longest shortcut that
  // contains it), so ".." from Download still reaches internal storage.
  std::string top = start, path = start, best;
  for (const auto& s : shortcuts) {
    bool inside = s.path == "/" || start == s.path || start.rfind(s.path + "/", 0) == 0;
    if (inside && s.path.size() > best.size()) best = s.path;
  }
  if (!best.empty()) top = best;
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

// --- Result page -----------------------------------------------------------

// The last error line the installer wrote ("E:...", log time stamp and prefix
// removed). The generic "Error in <file> (status N)" line is used only when no
// other error explains the failure.
inline std::string AbortReason(const std::string& log) {
  std::string best, generic;
  size_t pos = 0;
  while (pos < log.size()) {
    size_t end = log.find('\n', pos);
    if (end == std::string::npos) end = log.size();
    std::string line = log.substr(pos, end - pos);
    pos = end + 1;
    if (!line.empty() && line[0] == '[') {
      size_t close = line.find("] ");
      if (close != std::string::npos) line = line.substr(close + 2);
    }
    if (line.rfind("E:", 0) != 0) continue;
    line = line.substr(2);
    while (!line.empty() && isspace(static_cast<unsigned char>(line.front()))) line.erase(0, 1);
    while (!line.empty() && isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
    if (line.empty()) continue;
    bool is_generic = line.rfind("Error in ", 0) == 0 && line.find("(status ") != std::string::npos;
    (is_generic ? generic : best) = line;
  }
  return best.empty() ? generic : best;
}

enum class Outcome { kSuccess, kFailed, kConnectionLost };

inline std::vector<std::string> ResultHeaders(Outcome o, const std::string& reason) {
  std::vector<std::string> h;
  switch (o) {
    case Outcome::kSuccess:
      h = { "Installed", "The install finished without errors. Reboot to start the system." };
      break;
    case Outcome::kFailed:
      h = { "Install failed",
            "Nothing more was written after the error. The system may not boot if the "
            "install stopped part way: install a working zip before you reboot." };
      break;
    case Outcome::kConnectionLost:
      h = { "Install failed: USB disconnected",
            "The PC stopped sending the zip. Reconnect the cable and run the command again." };
      break;
  }
  if (o != Outcome::kSuccess) h.push_back("Reason: " + (reason.empty() ? "see the log" : reason));
  return h;
}
enum ResultButton : size_t { kReboot = 0, kViewLog, kSaveLog, kResultBack };
inline std::vector<std::string> ResultItems() {
  return { "Reboot system", "View log", "Save log", "Back" };
}

// Copies the log next to the user's files. Returns the saved path or "" with
// 'error' set.
inline std::string SaveLog(const std::string& log, const std::string& dir, time_t now,
                           std::string* error) {
  char name[64];
  struct tm tm{};
  localtime_r(&now, &tm);
  strftime(name, sizeof(name), "recovery-%Y%m%d-%H%M%S.log", &tm);
  std::string out = Join(dir, name);
  int in = open(log.c_str(), O_RDONLY | O_CLOEXEC);
  if (in < 0) {
    *error = "Log not found";
    return "";
  }
  int fd = open(out.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
  if (fd < 0) {
    *error = std::string("Cannot write to ") + dir + ": " + strerror(errno);
    close(in);
    return "";
  }
  char buf[64 * 1024];
  bool ok = true;
  for (;;) {
    ssize_t n = read(in, buf, sizeof(buf));
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) {
      ok = n == 0;
      break;
    }
    for (ssize_t i = 0; i < n;) {
      ssize_t w = write(fd, buf + i, n - i);
      if (w < 0 && errno == EINTR) continue;
      if (w <= 0) {
        ok = false;
        break;
      }
      i += w;
    }
    if (!ok) break;
  }
  close(in);
  ok = fsync(fd) == 0 && ok;
  ok = close(fd) == 0 && ok;
  if (!ok) {
    unlink(out.c_str());
    *error = "Saving the log failed";
    return "";
  }
  return out;
}

inline std::string ReadAll(const std::string& path) {
  std::string s;
  int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) return s;
  char buf[16 * 1024];
  for (ssize_t n; (n = read(fd, buf, sizeof(buf))) > 0;) s.append(buf, n);
  close(fd);
  return s;
}

// --- Sideload page ---------------------------------------------------------

enum class Link { kUnknown, kNoCable, kConnected, kLost, kNotSent };

// USB cable state from sysfs under 'sys' ("/sys"): 1 connected to a host,
// 0 not, -1 unknown. Old android_usb gadget first, then any configfs UDC.
inline int UsbState(const std::string& sys = "/sys") {
  std::string s = ReadAll(sys + "/class/android_usb/android0/state");
  if (!s.empty()) return s[0] == 'C' ? 1 : 0;  // CONNECTED or CONFIGURED
  DIR* dir = opendir((sys + "/class/udc").c_str());
  if (!dir) return -1;
  int state = -1;
  while (auto* de = readdir(dir)) {
    if (de->d_name[0] == '.') continue;
    std::string v = ReadAll(sys + "/class/udc/" + de->d_name + "/state");
    if (v.empty()) continue;
    bool up = v.rfind("configured", 0) == 0 || v.rfind("addressed", 0) == 0 ||
              v.rfind("default", 0) == 0 || v.rfind("powered", 0) == 0;
    state = std::max(state, up ? 1 : 0);
  }
  closedir(dir);
  return state;
}

inline Link LinkFor(int usb) {
  return usb < 0 ? Link::kUnknown : usb ? Link::kConnected : Link::kNoCable;
}

inline std::vector<std::string> SideloadHeaders(Link link) {
  const char* status = "Status: waiting for the PC";
  switch (link) {
    case Link::kUnknown:
      break;
    case Link::kNoCable:
      status = "Status: USB not connected. Plug in the cable";
      break;
    case Link::kConnected:
      status = "Status: USB connected, waiting for the PC to send";
      break;
    case Link::kLost:
      status = "USB disconnected. Reconnect and run the command again";
      break;
    case Link::kNotSent:
      status = "The PC did not start sending. Run the command again";
      break;
  }
  return { "ADB sideload",
           "1. Connect the phone to the PC with a USB cable.",
           "2. On the PC check with: adb devices (it shows \"sideload\").",
           "3. On the PC run: adb sideload file.zip",
           "Needs adb 1.0.32 or newer on the PC.",
           status };
}

// After one sideload round: wait again (cable pulled, or the PC never started
// sending), or end and show the result page.
enum class Next { kDone, kWaitAgain };
inline Next AfterSideload(bool installed, bool started, bool fuse_timeout, bool usb_connected,
                          bool cancelled, Link* link) {
  if (cancelled || installed || !started) return Next::kDone;
  if (!usb_connected) {
    *link = Link::kLost;
    return Next::kWaitAgain;
  }
  if (fuse_timeout) {
    *link = Link::kNotSent;
    return Next::kWaitAgain;
  }
  return Next::kDone;  // the package itself failed
}

}  // namespace install_ux
