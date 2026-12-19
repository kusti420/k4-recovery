#pragma once
// Recovery settings: key=value lines in /cache/recovery/settings, readable
// without /data. Pure C++ so the host test can exercise it.
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

// Theme engine API (screen_ui.cpp); weak so builds without it still link.
// ApplyTheme("") reloads the stored choice; any other id applies and stores it.
std::vector<std::string> ThemeList() __attribute__((weak));
bool ApplyTheme(const std::string& name) __attribute__((weak));
std::string CurrentTheme() __attribute__((weak));

namespace custom_settings {



constexpr const char* kFile = "/cache/recovery/settings";

// Named zones map to POSIX TZ strings, so no tzdata is needed in recovery.
struct Zone { const char* name; const char* tz; };
constexpr Zone kZones[] = {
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
  std::string zone = "UTC";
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
  bool operator==(const Settings& o) const {
    return zone == o.zone && clock24 == o.clock24 && brightness == o.brightness && dim == o.dim &&
           vibrate == o.vibrate && adb == o.adb &&
           sideload_reboot == o.sideload_reboot && install_awake == o.install_awake && verbose == o.verbose && save_log == o.save_log && joel == o.joel;
  }
};

inline std::string ShownTheme() { return CurrentTheme ? CurrentTheme() : "Default"; }

inline std::string NextTheme(const std::string& cur) {
  if (!ThemeList) return "Default";
  std::vector<std::string> list = ThemeList();
  if (list.empty()) return "Default";
  for (size_t i = 0; i < list.size(); ++i)
    if (list[i] == cur) return list[(i + 1) % list.size()];
  return list[0];
}

// Theme row: step to the next theme and store it through the engine.
inline void StepTheme(Settings& s) {
  s.theme = NextTheme(ShownTheme());
  if (ApplyTheme && s.theme != "Default") ApplyTheme(s.theme);
  s.theme = ShownTheme();
}

// At start, once /cache is mounted: load whatever theme was picked last.
inline void ThemeAtStart(Settings& s) {
  if (ApplyTheme) ApplyTheme("");
  s.theme = ShownTheme();
}

inline const char* ZoneTz(const std::string& name) {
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
    if (k == "zone") {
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
    else if (k == "save_log") {
      const int allowed[] = {kLogOff, kLogCache, kLogSdcard};
      s.save_log = ParseChoice(v, allowed, d.save_log);
    }
  }
  return s;
}

inline std::string Serialize(const Settings& s) {
  auto b = [](bool v) { return v ? "1" : "0"; };
  std::string out = "# k4 recovery settings\n";
  out += "zone=" + s.zone + "\n";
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
inline std::string NextZone(const std::string& z) {
  constexpr size_t n = sizeof(kZones) / sizeof(kZones[0]);
  for (size_t i = 0; i < n; ++i)
    if (z == kZones[i].name) return kZones[(i + 1) % n].name;
  return kZones[0].name;
}

// Rows of the Settings page. Fixed order; the page maps a row index to an action.
enum Row { kZone, kClock, kBright, kDimRow, kVibe, kTheme, kAdb, kSideload, kAwake, kVerbose, kSaveLog, kJoel, kReset, kRows };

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

// Page headers. When the debug bridge's live state differs from the stored
// choice, that is a status line here, not part of the value.
inline std::vector<std::string> Headers(const Settings& s, bool running) {
  std::vector<std::string> h{ "Settings" };
  if (running != s.adb) h.push_back(running ? "ADB is running until the next boot" : "ADB is stopped until the next boot");
  return h;
}

// One value style: a word or a number with its unit, no notes in brackets.
inline std::vector<std::string> Rows(const Settings& s, bool /* running */) {
  static const char* kLog[] = {"Off", "/cache", "/sdcard"};
  const std::string adb = s.adb ? "On" : "Off";
  return {
      Label("Time zone", s.zone),
      Label("Clock", s.clock24 ? "24-hour" : "12-hour"),
      Label("Brightness", s.brightness ? std::to_string(s.brightness) + "%" : "Default"),
      Label("Dim screen", DimText(s.dim)),
      Label("Vibrate on touch", s.vibrate ? "On" : "Off"),
      Label("Theme", s.theme),
      Label("ADB", adb),
      Label("After sideload", s.sideload_reboot ? "Reboot" : "Stay"),
      Label("Awake installing", s.install_awake ? "On" : "Off"),
      Label("Verbose log", s.verbose ? "On" : "Off"),
      Label("Save log on exit", kLog[s.save_log]),
      Label("Joel", s.joel ? "On" : "Off"),
      "Reset settings",
  };
}

}  // namespace custom_settings
