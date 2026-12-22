// Text whose place depends on its content keeps its alignment for any length:
//  - the installer's block-digit version banner keeps its columns through the
//    ui_print pipe (install.cpp) and the timestamped recovery log (console and
//    console-tail Activity), for a short and a long version;
//  - right-aligned Activity text (ADB on/off, percent) keeps its right edge in
//    every Activity style of every theme, bold advances included;
//  - centred labels are centred within 1 px for short and long strings.
//  - the log page with the real 9.3.230 installer output: rows at most 1.2x
//    the glyph height apart, one half-row gap for a run of blank lines, the
//    banner whole, in one column and inside the screen, no token split.
// Prints "align <theme> <what>: ..." per hit; any hit fails.
#include <cstdio>
#include <dirent.h>
#include <fstream>
#include <sstream>
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include "mock_ui.h"
#include "theme_host.h"
#include "recovery_ui/ui_print.h"

static int hits = 0;
#define HIT(...) (fprintf(stderr, "align " __VA_ARGS__), ++hits)

// Two banners as the installer prints them: 9.3.229 and a long version.
static const std::vector<std::string> kShort = {
  "  ___      _____     ____   ____    ___ ",
  " / _ \\    |___ /    |___ \\ |___ \\  / _ \\",
  "| (_) |     |_ \\      __) |  __) || (_) |",
  " \\__, | _  ___) | _  / __/  / __/  \\__, |",
  "   /_/ (_)|____/ (_)|_____||_____|   /_/",
};
static const std::vector<std::string> kLong = {
  "   ___      _____     ____   _____   ___       _  ___   ___   ___  ",
  "  / _ \\    |___ /    |___ \\ |___ /  / _ \\     / |/ _ \\ / _ \\ / _ \\ ",
  " | (_) |     |_ \\      __) |  |_ \\ | | | |    | | | | | | | | | | |",
  "  \\__, | _  ___) | _  / __/  ___) || |_| | _  | | |_| | |_| | |_| |",
  "    /_/ (_)|____/ (_)|_____||____/  \\___/ (_) |_|\\___/ \\___/ \\___/ ",
};

static std::string Rtrim(std::string s) {
  while (!s.empty() && s.back() == ' ') s.pop_back();
  return s;
}
static int Lead(const std::string& s) {
  const size_t i = s.find_first_not_of(' ');
  return i == std::string::npos ? 0 : static_cast<int>(i);
}

// The ui_print pipe: "ui_print <row>\n" must give the row back with its indent.
static void Pipe(const std::vector<std::string>& banner, const char* name) {
  for (const auto& row : banner) {
    const std::string line = "ui_print " + row + "\n";
    const std::string got = ui_print::Payload(line, line.find_first_of(" \n"));
    if (got != Rtrim(row)) HIT("installer %s ui_print: [%s] -> [%s]\n", name, row.c_str(), got.c_str());
  }
  if (!ui_print::Payload("ui_print\n", 8).empty()) HIT("installer ui_print: empty line not empty\n");
}

// install.cpp hands ui_print text over through ui_print::Payload, not Trim.
static void InstallUsesPayload() {
  std::ifstream f("install/install.cpp");
  std::stringstream ss;
  ss << f.rdbuf();
  const std::string s = ss.str();
  const size_t at = s.find("command == \"ui_print\"");
  if (at == std::string::npos || s.substr(at, 300).find("ui_print::Payload(") == std::string::npos)
    HIT("installer install.cpp: ui_print text does not go through ui_print::Payload\n");
}

// The recovery log stamps each line "[  476.180012] "; the art keeps its indent.
static std::string Log(const std::vector<std::string>& banner) {
  std::string log = "[    4.120000] Installing update...\n";
  double t = 476.18;
  for (const auto& row : banner) {
    char stamp[32];
    snprintf(stamp, sizeof(stamp), "[%12.6f] ", t += 0.000017);
    log += stamp + row + "\n";
  }
  return log;
}

static void Parsed(const std::vector<std::string>& banner, const char* name) {
  std::vector<ConsoleRow> rows;
  ParseConsole(Log(banner), 120, rows);
  for (const auto& row : banner) {
    bool found = false;
    for (const auto& r : rows) found |= r.text == Rtrim(row);
    if (!found) HIT("installer %s log: row [%s] lost its columns\n", name, row.c_str());
  }
}

// Pixel columns: the first glyph of every art row sits at base + indent * advance.
static void Pixels(ScreenRecoveryUI& ui, const std::string& id, const std::vector<std::string>& banner, const char* name,
                  const char* where, int adv) {
  int base = -100000;
  for (const auto& row : banner) {
    const std::string body = row.substr(Lead(row));
    const ScreenRecoveryUI::Span* hit = nullptr;
    // Art wider than the panel is cut with "..." (never wrapped): match the part drawn.
    for (auto& s : ui.spans) {
      std::string t = s.text.substr(Lead(s.text));
      if (t.size() >= 3 && t.compare(t.size() - 3, 3, "...") == 0) t.resize(t.size() - 3);
      if (t.size() >= std::min<size_t>(Rtrim(body).size(), 12) && Rtrim(body).compare(0, t.size(), t) == 0) hit = &s;
    }
    if (!hit) {
      HIT("%s %s %s: row [%s] not drawn whole\n", id.c_str(), where, name, row.c_str());
      continue;
    }
    const int first = hit->x + Lead(hit->text) * adv - Lead(row) * adv;
    if (base == -100000) base = first;
    if (std::abs(first - base) > 1)
      HIT("%s %s %s: row [%s] column off by %d px\n", id.c_str(), where, name, row.c_str(), first - base);
  }
}

static std::string WriteLog(const std::string& dir, const std::vector<std::string>& banner, const char* name) {
  const std::string p = dir + "/banner-" + name + ".log";
  std::ofstream(p) << Log(banner);
  return p;
}

static bool NoCase(const std::string& a, const std::string& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i)
    if (tolower(static_cast<unsigned char>(a[i])) != tolower(static_cast<unsigned char>(b[i]))) return false;
  return true;
}

// Left and right edge of the first span reading |text| (any case), or -1.
struct Edge { int l = -1, r = -1; };
static Edge EdgeOf(const ScreenRecoveryUI& ui, const std::string& text) {
  for (auto& s : ui.spans)
    if (NoCase(s.text, text)) return { s.x, s.r };
  return {};
}
// Two renders of one element with different text: it keeps its left edge, its
// right edge or its centre (within 1 px). Anything else moved with its content.
static bool Anchored(Edge a, Edge b) {
  if (a.l < 0 || b.l < 0) return true;
  return std::abs(a.l - b.l) <= 1 || std::abs(a.r - b.r) <= 1 || std::abs((a.l + a.r) - (b.l + b.r)) <= 2;
}

static void ActivityEdges(ScreenRecoveryUI& ui, const std::string& id) {
  using A = theme::Activity;
  for (A style : { A::Card, A::Sheet, A::Slab, A::Statusbar, A::ConsoleTail, A::Ring }) {
    for (int h : { 360, 1000 }) {
      if (h > 900 && style != A::ConsoleTail) continue;
      Edge r_adb[2], r_pct[2];
      for (int v = 0; v < 2; ++v) {
        ui.spans.clear();
        ui.act_home_ = false;
        ui.act_style_ = style;
        ui.act_rect_ = { 52, 2350 - h, 976, h };
        ui.activity_ = {};
        ui.activity_.label = "Installing";
        ui.activity_.detail = "Patching vendor";
        ui.activity_.state = 1;
        ui.activity_.show_percent = true;
        ui.activity_.percent = v ? 100 : 7;
        ui.activity_.usb = v == 0;
        ui.DrawActivityThemed();
        r_adb[v] = EdgeOf(ui, v == 0 ? "ADB on" : "ADB off");
        r_pct[v] = EdgeOf(ui, v ? "100%" : "7%");
      }
      const int s = static_cast<int>(style);
      if (!Anchored(r_adb[0], r_adb[1]))
        HIT("%s activity-style%d h%d: ADB on/off at %d..%d / %d..%d\n", id.c_str(), s, h, r_adb[0].l, r_adb[0].r,
            r_adb[1].l, r_adb[1].r);
      if (!Anchored(r_pct[0], r_pct[1]))
        HIT("%s activity-style%d h%d: 7%%/100%% at %d..%d / %d..%d\n", id.c_str(), s, h, r_pct[0].l, r_pct[0].r,
            r_pct[1].l, r_pct[1].r);
    }
  }
}

static void Centred(ScreenRecoveryUI& ui, const std::string& id) {
  for (bool bold : { false, true })
    for (const char* s : { "Failed", "Installed", "Patching block 200 of 400", "Version 24.0.1-UNOFFICIAL (20261219)" }) {
      ui.spans.clear();
      ui.TCenter(540, 1200, s, bold);
      if (ui.spans.empty()) continue;
      const int l = ui.spans.front().x, r = ui.spans.back().r;
      if (std::abs((l + r) - 1080) > 2)
        HIT("%s centre%s: \"%s\" spans %d..%d, centre %.1f\n", id.c_str(), bold ? "-bold" : "", s, l, r, (l + r) / 2.0);
    }
}

// The phone's text buffer: ui_print rows wrapped the way PrintV does.
static std::vector<std::string> Wrapped(const std::vector<std::string>& lines, size_t cols) {
  std::vector<std::string> rows;
  for (const auto& l : lines) {
    std::string row;
    for (char c : l) {
      if (row.size() >= cols && log_layout::ArtRow(row)) {
        row.replace(cols - 3, 3, "...");
        continue;
      }
      if (row.size() >= cols) {
        const size_t sp = log_layout::WrapAt(row.c_str(), row.size());
        rows.push_back(row.substr(0, sp));
        row = row.substr(sp);
      }
      row += c;
    }
    rows.push_back(row);
  }
  return rows;
}

static void LogPage(ScreenRecoveryUI& ui, const std::string& id) {
  std::ifstream f("tests/custom/fakeroot/ui_print230.txt");
  std::vector<std::string> lines;
  for (std::string l; std::getline(f, l);) {
    const std::string cmd = "ui_print " + l + "\n";
    lines.push_back(ui_print::Payload(cmd, 8));
  }
  assert(lines.size() > 20);
  const size_t cols = (1080 - 2 * 56) / ui.mono_w_;
  const auto rows = Wrapped(lines, cols);
  // No token split: a wrapped row ends at a separator when its line had one.
  for (size_t i = 0; i + 1 < rows.size(); ++i) {
    const std::string& a = rows[i];
    if (a.size() < cols || a.empty() || rows[i + 1].empty()) continue;
    if (!strchr(" /,:", a.back()) && a.substr(a.size() / 2).find_first_of(" /,:") != std::string::npos)
      HIT("%s log: token split \"%s|%s\"\n", id.c_str(), a.c_str(), rows[i + 1].c_str());
  }
  std::vector<std::string> newest(rows.rbegin(), rows.rend());
  const int pitch = ui.LogPitch();
  if (pitch * 10 > ui.mono_h_ * 12) HIT("%s log: row pitch %d > 1.2 x glyph %d\n", id.c_str(), pitch, ui.mono_h_);
  const auto shown = log_layout::Fit(newest, pitch, 1500);
  int blank_run = 0;
  for (const auto& r : shown) {
    blank_run = r.text.empty() ? blank_run + 1 : 0;
    if (blank_run > 1) HIT("%s log: two blank rows in a row\n", id.c_str());
    if (r.text.empty() && r.h * 2 > pitch) HIT("%s log: blank row %d px > half a row\n", id.c_str(), r.h);
  }
  ui.spans.clear();
  int ty = 400;
  for (const auto& r : shown) {
    if (!r.text.empty()) ui.DrawLogRow(56, ty, r.text);
    ty += r.h;
  }
  std::vector<std::string> banner;
  for (const auto& l : lines)
    if (log_layout::ArtRow(l) && l.find('_') != std::string::npos) banner.push_back(l);
  if (banner.size() != 5) HIT("%s log: banner rows %zu\n", id.c_str(), banner.size());
  Pixels(ui, id, banner, "230", "log", ui.mono_w_);
  for (auto& s : ui.spans)
    if (s.x < 0 || s.r > 1080 - 24) HIT("%s log: [%s] outside the screen %d..%d\n", id.c_str(), s.text.c_str(), s.x, s.r);
  // Cut at the top: an art block shows whole or not at all.
  for (int room = pitch * 3; room < pitch * 30; room += pitch / 3) {
    const auto part = log_layout::Fit(newest, pitch, room);
    int art = 0;
    for (const auto& r : part) art += log_layout::ArtRow(r.text) && r.text.find('_') != std::string::npos;
    if (art && art != 5) HIT("%s log: %d of 5 banner rows shown (room %d)\n", id.c_str(), art, room);
  }
}

int main() {
  Surface buffer(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buffer.get());
  char tmpl[] = "tests/custom/align.XXXXXX";
  const std::string dir = mkdtemp(tmpl);
  InstallUsesPayload();
  Pipe(kShort, "short");
  Pipe(kLong, "long");
  Parsed(kShort, "short");
  Parsed(kLong, "long");
  const std::string logs[2] = { WriteLog(dir, kShort, "short"), WriteLog(dir, kLong, "long") };

  std::vector<std::string> ids{ "default" };
  if (DIR* d = opendir("themes")) {
    while (dirent* e = readdir(d))
      if (e->d_name[0] != '.' && access((std::string("themes/") + e->d_name + "/theme.conf").c_str(), R_OK) == 0 &&
          std::string(e->d_name) != "default")
        ids.push_back(e->d_name);
    closedir(d);
  }
  std::sort(ids.begin() + 1, ids.end());
  ScreenRecoveryUI ui;
  for (const auto& id : ids) {
    assert(LoadThemeHost(ui, "themes/" + id, id));
    for (int b = 0; b < 2; ++b) {
      const auto& banner = b ? kLong : kShort;
      const char* name = b ? "long" : "short";
      // Console page (fixed font).
      ui.spans.clear();
      ui.console_open_ = true;
      ui.console_log_ = logs[b];
      ui.console_read_at_ = 0;
      ui.console_size_ = -1;
      ui.console_lines_.clear();
      ui.console_px_ = 0;
      ui.console_scroll_ = 0;
      ui.DrawBackdrop();
      ui.DrawPageHeader(true, false);
      ui.DrawConsole();
      Pixels(ui, id, banner, name, "console", ui.mono_w_);
      ui.console_open_ = false;
      // Console-tail Activity (theme font) on a sub page.
      ui.spans.clear();
      ui.console_read_at_ = 0;
      ui.console_size_ = -1;
      ui.console_lines_.clear();
      ui.act_home_ = false;
      ui.act_style_ = theme::Activity::ConsoleTail;
      ui.act_rect_ = { 0, 400, 1080, 1950 };
      ui.activity_ = {};
      ui.DrawActivityThemed();
      Pixels(ui, id, banner, name, "console-tail", ui.TCW());
    }
    ui.console_log_ = "/tmp/recovery.log";
    ActivityEdges(ui, id);
    LogPage(ui, id);
    Centred(ui, id);
    printf("%s\n", id.c_str());
  }
  unlink(logs[0].c_str());
  unlink(logs[1].c_str());
  rmdir(dir.c_str());
  printf("%d themes, %d hits\n", static_cast<int>(ids.size()), hits);
  return hits ? 1 : 0;
}
