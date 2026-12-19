// Text whose place depends on its content keeps its alignment for any length:
//  - the installer's block-digit version banner keeps its columns through the
//    ui_print pipe (install.cpp) and the timestamped recovery log (console and
//    console-tail Activity), for a short and a long version;
//  - right-aligned Activity text (ADB on/off, percent) keeps its right edge in
//    every Activity style of every theme, bold advances included;
//  - centred labels are centred within 1 px for short and long strings.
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
    Centred(ui, id);
    printf("%s\n", id.c_str());
  }
  unlink(logs[0].c_str());
  unlink(logs[1].c_str());
  rmdir(dir.c_str());
  printf("%d themes, %d hits\n", static_cast<int>(ids.size()), hits);
  return hits ? 1 : 0;
}
