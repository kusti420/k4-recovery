// Settings file read/write/defaults, then the Settings page rendered with the
// shared header, cards and Activity panel (same pitch as TextMenu::DrawItems).
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include <dirent.h>
#include "theme_host.h"
#include "recovery_ui/theme_picker.h"
#include "corner_check.h"

using namespace custom_settings;

// Host stand-in for the theme engine, with the same store rule as
// screen_ui.cpp: /cache/k4recovery/theme (here g_choice) is the only copy.
static std::string g_choice, g_current = "default";
static std::string ReadChoice() {
  FILE* f = fopen(g_choice.c_str(), "r");
  if (!f) return "default";
  char b[64] = {};
  if (!fgets(b, sizeof(b), f)) b[0] = 0;
  fclose(f);
  std::string id(b);
  while (!id.empty() && (id.back() == '\n' || id.back() == ' ')) id.pop_back();
  return id.empty() ? "default" : id;
}
std::vector<std::string> ThemeList() { return { "default", "retro-crt", "e-ink-paper", "terminal-cli" }; }
bool ApplyTheme(const std::string& name) {
  if (name.empty()) { g_current = ReadChoice(); return true; }
  g_current = name == "Default" ? "default" : name;
  FILE* f = fopen(g_choice.c_str(), "w");
  fprintf(f, "%s\n", g_current.c_str());
  fclose(f);
  return true;
}
std::string CurrentTheme() { return g_current; }

static std::string Read(const std::string& path) {
  std::string s;
  FILE* f = fopen(path.c_str(), "r");
  assert(f);
  char buf[256];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0) s.append(buf, n);
  fclose(f);
  return s;
}

// Pick in Settings, then in Advanced -> Theme (or the reverse), reboot: the last pick wins.
static void ThemeStoreTests(const std::string& dir) {
  g_choice = dir + "/theme";
  const std::string file = dir + "/settings-theme";
  remove(g_choice.c_str());
  auto reboot = [&] {
    g_current = "default";
    Settings s = Load(file);  // what ApplyAtStart reads once /cache is mounted
    ThemeAtStart(s);
    return s;
  };
  // Settings first, Advanced last.
  Settings s = Load(file);
  ApplyTheme("retro-crt"); s.theme = ShownTheme();     // Settings -> Theme picker
  assert(s.theme == "retro-crt" && Save(s, file));
  ApplyTheme("terminal-cli");         // Advanced -> Theme
  Settings b = reboot();
  assert(g_current == "terminal-cli" && b.theme == "terminal-cli");
  // Advanced first, Settings last.
  ApplyTheme("e-ink-paper");
  s = Load(file);
  s.theme = ShownTheme();
  ApplyTheme("terminal-cli"); s.theme = ShownTheme();
  assert(s.theme == "terminal-cli" && Save(s, file));
  ApplyTheme("retro-crt");
  s = Load(file);
  ApplyTheme("e-ink-paper"); s.theme = ShownTheme();
  assert(Save(s, file));
  b = reboot();
  assert(g_current == "e-ink-paper" && b.theme == "e-ink-paper");
  // The settings file never carries the theme; an old file's theme= is ignored.
  assert(Read(file).find("theme") == std::string::npos);
  FILE* f = fopen(file.c_str(), "a");
  fputs("theme=retro-crt\n", f);
  fclose(f);
  b = reboot();
  assert(g_current == "e-ink-paper");
  remove(file.c_str());
  remove(g_choice.c_str());
  g_current = "default";
}

static void UnitTests(const std::string& dir) {
  const Settings d;
  // Defaults: ADB open, 24 h clock, stock dim time, nothing saved on exit.
  assert(d.install_awake && d.adb && d.clock24 && d.dim == 120 && d.brightness == 0 && d.theme == "Default" &&
         d.save_log == kLogOff && d.zone == kPhoneZone && d.joel);
  // Joel: on by default, joel=0 turns the fish off, junk keeps it on.
  assert(!Parse("joel=0\n").joel && Parse("joel=1\n").joel && Parse("joel=fish\n").joel);
  // Missing file gives defaults.
  assert(Load(dir + "/missing") == d);
  // Round trip of every non-default value.
  Settings s;
  s.zone = "Tallinn"; s.clock24 = false; s.brightness = 40; s.dim = 30; s.vibrate = true;
  s.theme = "Ocean"; s.adb = false; s.sideload_reboot = true; s.install_awake = false; s.verbose = true; s.save_log = kLogSdcard;
  s.joel = false;
  const std::string path = dir + "/settings";
  assert(Save(s, path));
  assert(access((path + ".tmp").c_str(), F_OK) != 0);
  assert(Load(path) == s);
  assert(Read(path).find("zone=Tallinn\n") != std::string::npos);
  assert(Read(path).find("joel=0\n") != std::string::npos);
  assert(Rows(s, true)[kJoel].find("Joel") == 0 && Rows(s, true)[kJoel].find("Off") != std::string::npos);
  assert(Rows(d, true)[kJoel].find("On") != std::string::npos);
  // Garbage and out-of-range values keep defaults, known keys still parse, CRLF ok.
  Settings g = Parse("junk\nzone=Mars\nbrightness=55\ndim=-1\nadb=maybe\nsave_log=7\n"
                     "theme=\nclock24=0\r\nvibrate=on\n#dim=30\nbrightness=abc\n");
  assert(g.zone == kPhoneZone && g.brightness == 0 && g.dim == 120 && g.adb && g.save_log == kLogOff &&
         g.theme == "Default" && !g.clock24 && g.vibrate);
  // Save to an unwritable place fails cleanly.
  assert(!Save(s, dir + "/no/such/dir/settings"));
  // Rows with more than two values open a sheet: every value is one pick
  // away (both directions), the current one is selected and marked.
  for (int row : {int(kZone), int(kBright), int(kDimRow), int(kSaveLog)}) {
    assert(HasSheet(row));
    const Choice base = Choices(row, s);
    assert(base.values.size() > 2 && base.current < base.values.size());
    for (size_t i = 0; i < base.values.size(); ++i) {
      Settings t = s;
      ApplyChoice(row, i, t);
      const Choice c = Choices(row, t);
      assert(c.current == i && c.values[i] == base.values[i]);
      const auto sheet = SheetRows(c);
      assert(sheet[i] == c.values[i] + " (current)");
      for (auto& r : sheet) assert(r.size() <= 34);
      // The Settings row shows the value just picked.
      assert(Rows(t, true)[row].find(c.values[i]) != std::string::npos);
    }
  }
  for (int row : {int(kClock), int(kVibe), int(kTheme), int(kAdb), int(kSideload), int(kAwake), int(kVerbose)})
    assert(!HasSheet(row));
  {
    Settings t;
    ApplyChoice(kBright, 0, t);
    assert(t.brightness == 0 && Rows(t, true)[kBright].find("Default") != std::string::npos);
  }
  // One theme picker: Cancel on top, the saved theme marked and selected.
  {
    const std::vector<std::pair<std::string, std::string>> list{{"default", "Default"}, {"retro-crt", "Retro CRT"}};
    const auto rows = theme_picker::Rows(list, "retro-crt");
    assert(rows.size() == 3 && rows[0] == theme_picker::kCancelRow && rows[2] == "Retro CRT (saved)");
    assert(theme_picker::SavedRow(list, "retro-crt") == 2 && theme_picker::SavedRow(list, "gone") == 0);
    // Settings -> Theme opens that picker; Advanced has no second Theme entry.
    const std::string page = Read("recovery_ui/include/recovery_ui/custom_settings_page.h");
    assert(page.find("ShowThemePicker()") != std::string::npos);
    const std::string device = Read("recovery_ui/device.cpp");
    assert(device.find("\"Theme\"") == std::string::npos);
    // Save log now is a row; on-exit failures reach the screen.
    assert(page.find("case kSaveNow:") != std::string::npos && page.find("SaveLogNow(device)") != std::string::npos);
    const size_t exit_at = page.find("inline void SaveLogOnExit(RecoveryUI* ui)");
    assert(exit_at != std::string::npos && page.find("ui->Print", exit_at) < page.find("\n}\n", exit_at));
    // Reset asks first.
    assert(page.find("AskReset(device)") != std::string::npos);
  }
  // Every zone has a POSIX string the C library accepts.
  for (auto& z : kZones) {
    setenv("TZ", z.tz, 1);
    tzset();
    time_t t = 1766000000;
    tm l{};
    assert(localtime_r(&t, &l));
  }
  setenv("TZ", ZoneTz("Tallinn"), 1);
  tzset();
  time_t t = 1766000000;  // 2025-12-17 19:33:20 UTC, winter: UTC+2
  tm l{};
  localtime_r(&t, &l);
  assert(l.tm_hour == 21);
  // Saving the log: success names the file, every failure says why.
  {
    const std::string log = dir + "/recovery.log";
    FILE* f = fopen(log.c_str(), "w");
    fputs("line 1\n", f);
    fclose(f);
    LogSave ok = SaveLogInto(log, dir, "Internal storage", true);
    assert(ok.ok && ok.dest == dir + "/k4-recovery.log" && Read(ok.dest) == "line 1\n");
    assert(LogSaveText(ok) == "Saved the log to " + ok.dest);
    LogSave locked = SaveLogInto(log, dir, "Internal storage", false);
    assert(!locked.ok && locked.reason.find("Internal storage is not available") == 0);
    assert(LogSaveText(locked).find("Log not saved. ") == 0);
    LogSave nodir = SaveLogInto(log, dir + "/no/such", "/cache", true);
    assert(!nodir.ok && nodir.reason.find("Could not write") == 0);
    LogSave nolog = SaveLogInto(dir + "/missing.log", dir, "/cache", true);
    assert(!nolog.ok && nolog.reason.find("Could not read") == 0);
    remove(ok.dest.c_str());
    remove(log.c_str());
  }
  // Rows: one per setting, fit the card width (34 columns at 27 px from x=120).
  auto rows = Rows(s, true);
  assert(rows.size() == kRows);
  for (auto& r : rows) assert(r.size() <= 34);
  assert(rows[kAdb] == "ADB               Off");
  assert(Headers(s, true).size() == 2 && Headers(s, false).size() == 1);
  assert(rows[kAwake] == "Awake installing  Off");
  assert(rows[kClock] == "Clock             12-hour");
}

constexpr int kCharH = 48, kPad = kCharH, kSpacing = 8, kItemH = kCharH + 2 * kPad;

static void Render(ScreenRecoveryUI& ui, const std::vector<std::string>& items, size_t first,
                   int selection, const std::string& out, Surface& buffer, const std::string& id = "") {
  ui.spans.clear();
  ui.icons.clear();
  std::vector<corners::Target> rows;
  gr_color(0, 0, 0, 255);
  cairo_paint(ctx);
  ui.DrawBackdrop();
  ui.DrawPageHeader(true, false);
  int y = kPageTop, x = 24;
  gr_color(0xff, 0x71, 0x4a, 255);
  ui.DrawTextLine(x, y + kPad / 2, "Settings", false);
  y += kCharH + kPad + 12;
  const int start = y;
  for (size_t i = first; i < items.size() && y + kItemH <= kActivityTop; ++i) {
    const bool sel = static_cast<int>(i) == selection;
    ui.DrawCard(kPad + x, y, 1080 - (kPad + x) * 2, kItemH, sel ? 1 : 0);
    assert((y + kItemH / 2 - start) / (kItemH + kSpacing) == static_cast<int>(i - first));
    // Text must stay inside the card.
    assert(kPad * 2 + x + static_cast<int>(items[i].size()) * 27 <= 1080 - (kPad + x));
    gr_color(sel ? 255 : 0xd8, sel ? 255 : 0xd8, sel ? 255 : 0xd8, 255);
    ui.DrawTextLine(kPad * 2 + x, y + kPad, items[i], false);
    rows.push_back({ "row", { kPad + x, y, 1080 - (kPad + x) * 2, kItemH } });
    y += kItemH + kSpacing;
  }
  assert(y <= kActivityTop);
  ui.progressBarType = ScreenRecoveryUI::EMPTY; ui.op_ = {};
  ui.DrawActivity();
  auto targets = corners::PageTargets();
  targets.insert(targets.end(), rows.begin(), rows.end());
  const size_t slash = out.rfind('/');
  std::string page = out.substr(slash + 1);
  page = page.substr(0, page.size() - 4);
  corners::Check(ui, buffer.get(), id, page, targets, true);
  cairo_surface_flush(buffer.get());
  assert(!cairo_surface_write_to_png(buffer.get(), out.c_str()));
}

int main(int argc, char** argv) {
  assert(argc > 2);
  UnitTests(argv[1]);
  ThemeStoreTests(argv[1]);
  Surface buffer(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buffer.get());
  ScreenRecoveryUI ui;
  ui.home.dashboard = false;
  const std::string out = argv[2];
  Settings s;
  Current() = s;
  Render(ui, Rows(s, true), 0, 0, out + "/settings-top.png", buffer);
  Render(ui, Rows(s, true), 3, 11, out + "/settings-bottom.png", buffer);
  s.zone = "Tallinn"; s.clock24 = false; s.brightness = 60; s.dim = 0; s.adb = false;
  s.save_log = kLogCache; s.vibrate = true;
  Current() = s;
  Render(ui, Rows(s, false), 0, 6, out + "/settings-changed.png", buffer);
  // The Settings page in every theme, for the safe-area test.
  std::vector<std::string> ids;
  if (DIR* d = opendir("themes")) {
    while (dirent* e = readdir(d))
      if (e->d_name[0] != '.' && access((std::string("themes/") + e->d_name + "/theme.conf").c_str(), R_OK) == 0)
        ids.push_back(e->d_name);
    closedir(d);
  }
  for (auto& id : ids) {
    assert(LoadThemeHost(ui, "themes/" + id, id));
    Render(ui, Rows(s, false), 0, 6, out + "/settings-" + id + ".png", buffer, id);
    Render(ui, Rows(s, false), 3, 11, out + "/settings-" + id + "-bottom.png", buffer, id);
  }
  if (corners::hits) {
    fprintf(stderr, "%ld boxes in the rounded corners or the camera hole\n", corners::hits);
    abort();
  }
  cairo_destroy(ctx);
}
