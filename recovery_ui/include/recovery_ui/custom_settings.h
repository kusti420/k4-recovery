#pragma once
// Recovery settings: key=value lines in /cache/recovery/settings, readable
// without /data. Pure C++ so the host test can exercise it.
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "recovery_ui/clock_fix.h"

// Theme engine API (screen_ui.cpp); weak so builds without it still link.
// ApplyTheme("") reloads the stored choice; any other id applies and stores it.
std::vector<std::string> ThemeList() __attribute__((weak));
bool ApplyTheme(const std::string& name) __attribute__((weak));
std::string CurrentTheme() __attribute__((weak));
// The display name of a theme id (theme.conf name; "Default" for the default).
std::string ThemeName(const std::string& id) __attribute__((weak));

namespace custom_settings {



constexpr const char* kFile = "/cache/recovery/settings";

// Named zones map to POSIX TZ strings, so no tzdata is needed in recovery.
// "Phone" follows the phone's own zone (persist.sys.timezone, clock_fix.h).
struct Zone { const char* name; const char* tz; };
constexpr const char* kPhoneZone = "Phone";
constexpr Zone kZones[] = {
    {kPhoneZone, "UTC0"},  // tz: only until the phone's zone is known, with the clock hidden
    {"UTC", "UTC0"},
    {"London", "GMT0BST,M3.5.0/1,M10.5.0"},
    {"Berlin", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Tallinn", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
    {"Moscow", "MSK-3"},
    {"Dubai", "<+04>-4"},
    {"India", "IST-5:30"},
    {"Beijing", "CST-8"},
    {"Tokyo", "JST-9"},
    {"Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
    {"Sao Paulo", "<-03>3"},
    {"New York", "EST5EDT,M3.2.0,M11.1.0"},
    {"Chicago", "CST6CDT,M3.2.0,M11.1.0"},
    {"Los Angeles", "PST8PDT,M3.2.0,M11.1.0"},
};
constexpr int kBrightness[] = {10, 20, 30, 40, 50, 60, 70, 80, 90, 100};
constexpr int kDim[] = {0, 15, 30, 60, 120, 300, 600};  // seconds, 0 = never
enum SaveLog { kLogOff = 0, kLogCache = 1, kLogSdcard = 2 };

struct Settings {
  std::string zone = kPhoneZone;
  bool clock24 = true;
  int brightness = 0;  // 0 = device default (ro.recovery.ui.brightness_normal_percent)
  int dim = 120;
  bool vibrate = false;
  // Shown on the Theme row only. The theme lives in /cache/recovery/theme,
  // owned by the theme engine; it is never read from or written to this file.
  std::string theme = "Default";
  bool adb = true;
  bool sideload_reboot = false;
  bool install_awake = true;  // no dimming while a sideload runs
  bool verbose = false;
  int save_log = kLogOff;
  bool joel = true;  // the spinning fish
  bool automount = true;  // mount partitions at start
  bool operator==(const Settings& o) const {
    return zone == o.zone && clock24 == o.clock24 && brightness == o.brightness && dim == o.dim &&
           vibrate == o.vibrate && adb == o.adb &&
           sideload_reboot == o.sideload_reboot && install_awake == o.install_awake && verbose == o.verbose && save_log == o.save_log &&
           joel == o.joel && automount == o.automount;
  }
};

inline std::string ShownTheme() { return CurrentTheme ? CurrentTheme() : "Default"; }
// What the Theme row shows: the theme's name, never its id.
inline std::string ThemeLabel(const std::string& id) {
  if (id.empty() || id == "default" || id == "Default") return "Default";
  return ThemeName ? ThemeName(id) : id;
}

// The Theme row opens the previewing theme picker (ShowThemePicker), the same
// page as before in Advanced; the row only shows what is stored.

// At start, once /cache is mounted: load whatever theme was picked last.
inline void ThemeAtStart(Settings& s) {
  if (ApplyTheme) ApplyTheme("");
  s.theme = ShownTheme();
}

inline const char* ZoneTz(const std::string& name) {
  if (name == kPhoneZone) {
    const auto& k = clock_fix::Known();
    return k.posix.empty() ? "UTC0" : k.posix.c_str();
  }
  for (auto& z : kZones)
    if (name == z.name) return z.tz;
  return "UTC0";
}

inline bool ParseBool(const std::string& v, bool def) {
  if (v == "1" || v == "true" || v == "on") return true;
  if (v == "0" || v == "false" || v == "off") return false;
  return def;
}

// Strict integer parse with range and allowed set; anything else keeps the default.
template <size_t N>
inline int ParseChoice(const std::string& v, const int (&allowed)[N], int def) {
  if (v.empty() || v.size() > 6) return def;
  char* end = nullptr;
  long n = strtol(v.c_str(), &end, 10);
  if (*end) return def;
  for (int a : allowed)
    if (a == n) return a;
  return def;
}

inline Settings Parse(const std::string& text) {
  Settings s;
  const Settings d;
  bool zone_v2 = false;
  size_t pos = 0;
  while (pos < text.size()) {
    size_t nl = text.find('\n', pos);
    std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
    pos = nl == std::string::npos ? text.size() : nl + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    std::string k = line.substr(0, eq), v = line.substr(eq + 1);
    if (k == "zone_v") zone_v2 = v == "2";
    else if (k == "zone") {
      for (auto& z : kZones)
        if (v == z.name) s.zone = v;
    } else if (k == "clock24") s.clock24 = ParseBool(v, d.clock24);
    else if (k == "brightness") s.brightness = v == "0" ? 0 : ParseChoice(v, kBrightness, d.brightness);
    else if (k == "dim") s.dim = ParseChoice(v, kDim, d.dim);
    else if (k == "vibrate") s.vibrate = ParseBool(v, d.vibrate);
    else if (k == "theme") {  // old files: ignored, see Settings::theme
    } else if (k == "adb") s.adb = ParseBool(v, d.adb);
    else if (k == "sideload_reboot") s.sideload_reboot = ParseBool(v, d.sideload_reboot);
    else if (k == "install_awake") s.install_awake = ParseBool(v, d.install_awake);
    else if (k == "verbose") s.verbose = ParseBool(v, d.verbose);
    else if (k == "joel") s.joel = ParseBool(v, d.joel);
    else if (k == "automount") s.automount = ParseBool(v, d.automount);
    else if (k == "save_log") {
      const int allowed[] = {kLogOff, kLogCache, kLogSdcard};
      s.save_log = ParseChoice(v, allowed, d.save_log);
    }
  }
  // Files from before the Phone zone wrote the old default, zone=UTC, without
  // anyone picking it: they follow the phone. A UTC picked now is kept (zone_v=2).
  if (!zone_v2 && s.zone == "UTC") s.zone = kPhoneZone;
  return s;
}

inline std::string Serialize(const Settings& s) {
  auto b = [](bool v) { return v ? "1" : "0"; };
  std::string out = "# k4 recovery settings\n";
  out += "zone_v=2\nzone=" + s.zone + "\n";
  out += std::string("clock24=") + b(s.clock24) + "\n";
  out += "brightness=" + std::to_string(s.brightness) + "\n";
  out += "dim=" + std::to_string(s.dim) + "\n";
  out += std::string("vibrate=") + b(s.vibrate) + "\n";
  out += std::string("adb=") + b(s.adb) + "\n";
  out += std::string("sideload_reboot=") + b(s.sideload_reboot) + "\n";
  out += std::string("install_awake=") + b(s.install_awake) + "\n";
  out += std::string("verbose=") + b(s.verbose) + "\n";
  out += "save_log=" + std::to_string(s.save_log) + "\n";
  out += std::string("joel=") + b(s.joel) + "\n";
  out += std::string("automount=") + b(s.automount) + "\n";
  return out;
}

// Missing or unreadable file gives defaults.
inline Settings Load(const std::string& path = kFile) {
  FILE* f = fopen(path.c_str(), "re");
  if (!f) return {};
  std::string text;
  char buf[512];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && text.size() < 16384) text.append(buf, n);
  fclose(f);
  return Parse(text);
}

// Temporary file, fsync, rename, fsync of the directory: a cut power leaves
// either the old file or the new one, never an empty or torn one.
inline bool WriteDurably(const std::string& path, const std::string& text) {
  const std::string tmp = path + ".tmp";
  int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0660);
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
  const size_t slash = path.rfind('/');
  const std::string dir = slash == std::string::npos ? "." : slash == 0 ? "/" : path.substr(0, slash);
  const int dfd = open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (dfd < 0) return false;
  ok = fsync(dfd) == 0;
  close(dfd);
  return ok;
}

inline bool Save(const Settings& s, const std::string& path = kFile) {
  return WriteDurably(path, Serialize(s));
}

// The settings in effect; read by the status bar clock and the touch handler.
// Defined once in ui.cpp (librecovery_ui) so every module shares one copy.
Settings& Current();

// Next value in a cycle.
template <typename T, size_t N>
inline T Next(const T (&list)[N], const T& v) {
  for (size_t i = 0; i < N; ++i)
    if (list[i] == v) return list[(i + 1) % N];
  return list[0];
}
// The status bar shows a clock only when it is right: the system time came
// from the phone's offset, and the zone is known (picked, or the phone's).
inline bool ClockKnown(const std::string& zone) {
  const auto& k = clock_fix::Known();
  return k.time_ok && (zone != kPhoneZone || !k.posix.empty());
}

inline std::string NextZone(const std::string& z) {
  constexpr size_t n = sizeof(kZones) / sizeof(kZones[0]);
  for (size_t i = 0; i < n; ++i)
    if (z == kZones[i].name) return kZones[(i + 1) % n].name;
  return kZones[0].name;
}

// Rows of the Settings page. Fixed order; the page maps a row index to an action.
enum Row { kZone, kClock, kBright, kDimRow, kVibe, kTheme, kAdb, kSideload, kAwake, kVerbose, kSaveLog, kAutomount, kJoel, kReset, kSaveNow, kRows };

inline std::string Label(const std::string& name, const std::string& value) {
  std::string s = name;
  const size_t col = 18;
  s.append(s.size() < col ? col - s.size() : 1, ' ');
  return s + value;
}

inline std::string DimText(int d) {
  if (d == 0) return "Never";
  return d < 60 ? std::to_string(d) + " s" : std::to_string(d / 60) + " min";
}

inline const char* SaveLogText(int where) {
  static const char* kLog[] = {"Off", "/cache", "Internal storage"};
  return kLog[where >= kLogOff && where <= kLogSdcard ? where : kLogOff];
}
constexpr int kBrightSteps[] = {0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100};
inline std::string BrightText(int b) { return b ? std::to_string(b) + "%" : "Default"; }

// Page headers. When the debug bridge's live state differs from the stored
// choice, that is a status line here, not part of the value.
inline std::vector<std::string> Headers(const Settings& s, bool running) {
  std::vector<std::string> h{ "Settings" };
  if (running != s.adb) h.push_back(running ? "ADB is running until the next boot" : "ADB is stopped until the next boot");
  return h;
}

// One value style: a word or a number with its unit, no notes in brackets.
inline std::vector<std::string> Rows(const Settings& s, bool /* running */) {
  const std::string adb = s.adb ? "On" : "Off";
  return {
      Label("Time zone", s.zone),
      Label("Clock", s.clock24 ? "24-hour" : "12-hour"),
      Label("Brightness", BrightText(s.brightness)),
      Label("Dim screen", DimText(s.dim)),
      Label("Vibrate on touch", s.vibrate ? "On" : "Off"),
      Label("Theme", ThemeLabel(s.theme)),
      Label("ADB", adb),
      Label("After sideload", s.sideload_reboot ? "Reboot" : "Stay"),
      Label("Awake installing", s.install_awake ? "On" : "Off"),
      Label("Verbose log", s.verbose ? "On" : "Off"),
      Label("Save log on exit", SaveLogText(s.save_log)),
      Label("Mount at start", s.automount ? "On" : "Off"),
      Label("Joel", s.joel ? "On" : "Off"),
      "Reset settings",
      "Save log now",
  };
}

// Copy of this session's log, with the reason on screen when it fails.
struct LogSave {
  bool ok = false;
  std::string dest, reason;
};
constexpr const char* kLogName = "k4-recovery.log";

// |ready| is false when |place| could not be mounted or is not writable (a
// locked /data looks like that).
inline LogSave SaveLogInto(const std::string& log_path, const std::string& dir, const std::string& place,
                           bool ready) {
  LogSave r;
  r.dest = dir + "/" + kLogName;
  if (!ready) {
    r.reason = place + " is not available (is data locked?)";
    return r;
  }
  FILE* f = fopen(log_path.c_str(), "re");
  if (!f) {
    r.reason = "Could not read " + log_path + ": " + strerror(errno);
    return r;
  }
  std::string text;
  char buf[4096];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0) text.append(buf, n);
  fclose(f);
  if (!WriteDurably(r.dest, text)) {
    r.reason = "Could not write " + r.dest + ": " + strerror(errno);
    return r;
  }
  r.ok = true;
  return r;
}

inline std::string LogSaveText(const LogSave& r) {
  return r.ok ? "Saved the log to " + r.dest : "Log not saved. " + r.reason;
}

// Rows with more than two values open a sheet listing every value, so any
// value is one pick away in either direction; on/off rows just flip.
struct Choice {
  std::string title;
  std::vector<std::string> values;
  size_t current = 0;
};
inline bool HasSheet(int row) { return row == kZone || row == kBright || row == kDimRow || row == kSaveLog; }

inline Choice Choices(int row, const Settings& s) {
  Choice c;
  auto add = [&c](const std::string& v, bool cur) {
    if (cur) c.current = c.values.size();
    c.values.push_back(v);
  };
  switch (row) {
    case kZone:
      c.title = "Time zone";
      for (auto& z : kZones) add(z.name, s.zone == z.name);
      break;
    case kBright:
      c.title = "Brightness";
      for (int b : kBrightSteps) add(BrightText(b), s.brightness == b);
      break;
    case kDimRow:
      c.title = "Dim screen";
      for (int d : kDim) add(DimText(d), s.dim == d);
      break;
    case kSaveLog:
      c.title = "Save log on exit";
      for (int w = kLogOff; w <= kLogSdcard; ++w) add(SaveLogText(w), s.save_log == w);
      break;
  }
  return c;
}

// Sheet rows: the current value is marked, so it stays visible in the list.
inline std::vector<std::string> SheetRows(const Choice& c) {
  std::vector<std::string> rows = c.values;
  if (c.current < rows.size()) rows[c.current] += " (current)";
  return rows;
}

inline void ApplyChoice(int row, size_t idx, Settings& s) {
  switch (row) {
    case kZone:
      if (idx < sizeof(kZones) / sizeof(kZones[0])) s.zone = kZones[idx].name;
      break;
    case kBright:
      if (idx < sizeof(kBrightSteps) / sizeof(kBrightSteps[0])) s.brightness = kBrightSteps[idx];
      break;
    case kDimRow:
      if (idx < sizeof(kDim) / sizeof(kDim[0])) s.dim = kDim[idx];
      break;
    case kSaveLog:
      if (idx <= kLogSdcard) s.save_log = static_cast<int>(idx);
      break;
  }
}

}  // namespace custom_settings
