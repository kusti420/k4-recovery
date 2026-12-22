// Render every sub page shape with the shared header, cards and Activity panel.
// The menu loop mirrors TextMenu::DrawItems: same pitch, same highlight boxes,
// so the rows drawn here are the rows SelectMenu hits.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include "theme_host.h"
#include "recovery_ui/ui_strings.h"
#include "corner_check.h"
#include "art_check.h"
#include "recovery_ui/install_ux.h"
#include <map>
#include <algorithm>
#include "recovery_ui/custom_settings.h"

// The theme engine's names (screen_ui.cpp ThemeName), here from the loaded theme.conf.
std::map<std::string, std::string> g_theme_names;
std::string ThemeName(const std::string& id) {
  auto it = g_theme_names.find(id);
  return it == g_theme_names.end() ? id : it->second;
}

// font_menu.png is 2592x96: 48 px glyphs. MenuItemPadding() = char height, spacing 8.
constexpr int kCharH = 48, kPad = kCharH, kSpacing = 8, kItemH = kCharH + 2 * kPad;

enum class Panel { Ready, Touch, Decrypting, Installing, Installed, Failed };

struct Page {
  const char* name;
  std::vector<std::string> headers, items, log;
  int selection = 0;
  bool long_press = false;
  Panel panel = Panel::Ready;
  int progress = -1;  // graphics mode: -1 none
  std::string root = "tests/custom/fakeroot/ready";
  bool console = false, encrypted = false;
  std::string log_file = "tests/custom/fakeroot/console.log";
  double scroll_px = 0;
};

void text(ScreenRecoveryUI& ui, int x, int y, const std::string& s, int r, int g, int b) {
  gr_color(r, g, b, 255);
  ui.DrawTextLine(x, y, s, false);
}

// Cards text must stay inside: left, top, right, bottom.
struct Box { int l, t, r, b; };
std::vector<Box> cards;

// Every independent page must show its own result, even after another theme's install.
void CheckPanel(const ScreenRecoveryUI& ui, const Page& p) {
  if ((p.console || ui.theme_.activity == theme::Activity::ConsoleTail) && ui.console_log_ != p.log_file) {
    fprintf(stderr, "%s/%s unexpected console source: %s instead of %s\n", ui.theme_.id.c_str(),
            p.name, ui.console_log_.c_str(), p.log_file.c_str());
    abort();
  }
  const auto& a = ui.activity_;
  switch (p.panel) {
    case Panel::Ready: if (a.state == 0 && a.label == "Ready") return; break;
    case Panel::Touch: if (a.state == 1 && a.label == "Starting: touch...") return; break;
    case Panel::Decrypting: if (a.state == 1 && a.label == "Starting: mounts..." && a.detail == "Decrypting Data...") return; break;
    case Panel::Installing: if (a.state == 1 && a.show_percent && a.percent == p.progress) return; break;
    case Panel::Installed: if (a.state == 2 && a.label == "Install complete") return; break;
    case Panel::Failed: if (a.state == 3 && a.label == "Install failed") return; break;
  }
  fprintf(stderr, "%s/%s unexpected Activity: %s (%s), state %d, percent %d\n",
          ui.theme_.id.c_str(), p.name, a.label.c_str(), a.detail.c_str(), a.state, a.percent);
  abort();
}

void draw(ScreenRecoveryUI& ui, const Page& p) {
  // These are independent snapshots. Reset both the operation and the panel
  // owner, including the ink it retains across short gaps between events.
  ui.op_ = {};
  ui.arbiter_ = {};
  ui.activity_ = {};
  ui.last_step_.clear();
  ui.progressBarType = ScreenRecoveryUI::EMPTY;
  if (p.panel == Panel::Installing || p.panel == Panel::Installed || p.panel == Panel::Failed) {
    ui.op_.Begin(operation::Kind::kInstall, "K4_UN1CA_9.3.229-9367febc_20261218_a52sxq-sign.zip", now());
    if (p.progress >= 0) {
      ui.progressBarType = ScreenRecoveryUI::DETERMINATE;
      ui.progress = p.progress / 100.f;
      ui.last_step_ = "Installing system (2.1 / 6.0 GiB) from K4_UN1CA_9.3.229-9367febc_20261218_a52sxq-sign.zip";
      ui.op_.Step(ui.last_step_);
      ui.op_.Progress(p.progress);
    }
    if (p.panel == Panel::Installed) ui.op_.End(true, "Install complete", now());
    if (p.panel == Panel::Failed) ui.op_.End(false, "Install failed", now());
  }
  ui.spans.clear();
  const theme::Rect pa = ui.theme_.is_default() ? theme::kPageActivity : theme::PageActivityOf(ui.theme_);
  cards = {{0, 0, 1080, 2400}, {pa.x, pa.y, pa.x + pa.w, std::max(pa.y + pa.h, 2350)}};
  if (p.console) cards.push_back({24, kPageTop - 10, 1056, kActivityTop - 30});
  gr_color(0, 0, 0, 255);
  cairo_paint(ctx);
  ui.sys_root_ = p.root;
  ui.startup_next_ = 0;
  android::base::props["ro.crypto.state"] = p.encrypted ? "encrypted" : "unencrypted";
  // The split console also reads the log on ordinary menu pages. Set the
  // source and discard any cached rows before either consumer draws.
  ui.console_log_ = p.log_file;
  ui.console_read_at_ = 0;
  ui.console_size_ = -1;
  ui.console_lines_.clear();
  ui.console_scroll_ = 0;
  ui.console_px_ = p.scroll_px;
  ui.DrawBackdrop();
  if (p.console) {
    ui.console_open_ = true;
    ui.page_name_ = "Console";
    ui.DrawPageHeader(true, false);
    ui.DrawConsole();
    ui.DrawActivity();
    ui.console_open_ = false;
    return;
  }
  const bool menu = !p.items.empty();
  // As draw_menu_and_text_buffer_locked: page name and items for the header and markers.
  ui.page_name_ = menu ? ScreenRecoveryUI::PageNameOf(p.headers) : p.progress < 0 ? "Log" : "Install";
  ui.page_items_ = p.items;
  ui.DrawPageHeader(menu, menu && p.selection == -1);
  // x = margin_width_ (at least 40) + kMenuIndent, as on the phone.
  int y = kPageTop, x = 40 + 24;
  // Named and unnamed styled menus share the same width and height budget.
  if (!p.headers.empty()) y += ui.DrawPageHeadings(x, y, p.headers);
  if (menu) {
    const int start = y + 12;
    y += 12;
    for (size_t i = 0; i < p.items.size(); ++i) {
      const bool sel = static_cast<int>(i) == p.selection;
      const bool danger = p.items[i].find("Format") != std::string::npos;
      const int kind = sel ? (p.long_press ? 2 : 1) + (danger ? 2 : 0) : 0;
      if (ui.theme_.is_default()) ui.DrawCard(kPad + x, y, 1080 - (kPad + x) * 2, kItemH, kind);
      else ui.DrawRowThemed(kPad + x, y, 1080 - (kPad + x) * 2, kItemH, kind);
      // Touch row from SelectMenu for the card centre must be this item.
      assert((y + kItemH / 2 - start) / (kItemH + kSpacing) == static_cast<int>(i));
      ui.DrawMenuRow(kPad + x, y, 1080 - (kPad + x) * 2, kItemH, p.items[i], sel);
      // List rows are full-bleed: the row is the whole width.
      if (!ui.theme_.is_default() && ui.theme_.row_style == theme::RowStyle::List) cards.push_back({40, y, 1080 - 32, y + kItemH});
      else cards.push_back({kPad + x, y, 1080 - (kPad + x), y + kItemH});
      y += kItemH + kSpacing;
    }
    // The key hint line (key_nav.h) sits under the last row, above the panel.
    const int hint_top = kActivityTop - ui.char_height_ - 24;
    assert(y <= hint_top);
    // As screen_ui.cpp: themes draw it in their mute, lifted to 4.5:1.
    const theme::Rgb hint = ui.theme_.is_default() ? theme::Rgb{ 0x9a, 0x9a, 0x9a } : theme::Readable(ui.theme_.mute, ui.theme_.bg);
    gr_color(hint.r, hint.g, hint.b, 255);
    if (!ui.body_font_w_) ui.DrawTextLine(x, hint_top + 8, ui_strings::kKeyHint, false);
    else ui.BText(x, hint_top + 8, ui_strings::kKeyHint, false);
    assert(x + static_cast<int>(strlen(ui_strings::kKeyHint)) * ui.char_width_ <= 1056);
  }
  int ty = (menu ? kActivityTop : kActivityTop - 48) - kCharH;
  // The text buffer wraps at print time to text_cols_ (screen width / char width).
  std::vector<std::string> rows;
  // WrapCols(): log rows use the fixed font in every theme.
  const size_t tcols = (1080 - 2 * 56) / std::max(ui.char_width_, ui.mono_w_);
  // As ScreenRecoveryUI::PrintV: wrap at the last space past half the row.
  for (auto& l : p.log)
    for (size_t at = 0; at < l.size();) {
      size_t n = std::min(tcols, l.size() - at);
      if (at + n < l.size()) {
        size_t sp = n;
        while (sp > tcols / 2 && l[at + sp - 1] != ' ') --sp;
        if (sp > tcols / 2) n = sp;
      }
      rows.push_back(l.substr(at, n));
      at += n;
    }
  if (!menu && p.progress < 0 && !rows.empty()) {
    // As draw_menu_and_text_buffer_locked: a card sized to the log, from the top.
    const int pitch = ui.LogPitch();
    const size_t fit = std::max(1, (kActivityTop - 8 - y - 48) / pitch);
    if (rows.size() > fit) rows.erase(rows.begin(), rows.end() - fit);
    ui.DrawLogPanel(24, y - 16, 1032, static_cast<int>(rows.size()) * pitch + 48);
    int ly = y + 8;
    for (auto& r : rows) {
      ui.DrawLogRow(56, ly, r);
      ly += pitch;
    }
    rows.clear();
  }
  const int pitch = ui.LogPitch();
  ty = (menu ? kActivityTop : kActivityTop - 48) - pitch;
  for (auto it = rows.rbegin(); it != rows.rend() && ty >= y; ++it, ty -= pitch) ui.DrawLogRow(56, ty, *it);
  if (p.progress >= 0) ui.DrawInstallHero();
  ui.DrawActivity();
}

// A named sub page shows its name as the headline (engine type, right of the
// back arrow, in the header band) and the page art carries no baked title there.
void Headline(const ScreenRecoveryUI& ui, const Page& p, cairo_surface_t* bare, std::vector<art::Hit>& found) {
  if (p.console || p.items.empty() || ui.page_name_.empty() || ui.page_name_.back() == '?') return;
  std::string want = ui.page_name_, got;
  if (!ui.theme_.is_default() && ui.theme_.page_upper) want = Upper(want);
  for (const auto& s : ui.spans)
    if (s.y >= 150 && s.y < 396 && s.x >= 140) got += (got.empty() ? "" : " ") + s.text;
  if (got != want) found.push_back({ "headline", "\"" + got + "\" instead of \"" + want + "\"", { 140, 150, 900, 246 } });
  // Baked type: in the glyph-free header band right of the back arrow, rows
  // crossed by many sharp edges (letters), not plates, rules or gradients.
  cairo_surface_flush(bare);
  const unsigned char* d = cairo_image_surface_get_data(bare);
  const int stride = cairo_image_surface_get_stride(bare);
  int texty = 0;
  for (int y = 160; y < 380; ++y) {
    int edges = 0;
    for (int x = 181; x < 1040; ++x) {
      const unsigned char *a = d + y * stride + x * 4, *b = a - 4;
      if (std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2]) > 90) ++edges;
    }
    texty += edges >= 10;
  }
  if (texty >= 12) found.push_back({ "headline", "baked type in the header band (" + std::to_string(texty) + " rows)", { 180, 160, 860, 220 } });
}

// Sub pages: no Activity text shares the rows of the console button (only its label).
void PillRow(const ScreenRecoveryUI& ui, const Page& p, std::vector<art::Hit>& found) {
  // Log-shaped panels (console-tail): a line beside the button reads as covered.
  if (p.console || p.progress >= 0 || ui.theme_.is_default() || ui.theme_.activity != theme::Activity::ConsoleTail) return;
  const theme::Rect c = ui.theme_.is_default() ? theme::kPageConsole : theme::PageConsoleOf(ui.theme_);
  for (const auto& s : ui.spans) {
    const int h = s.h ? s.h : 40;
    if (s.y + h <= c.y || s.y >= c.y + c.h || s.y < kActivityTop) continue;
    if (s.x >= c.x && s.r <= c.x + c.w) continue;  // the button's own label
    if (c.w >= 1000) continue;  // a full-width console bar: its own text
    found.push_back({ "pill", s.text, { s.x, s.y, std::max(1, s.r - s.x), h } });
  }
}

// Settings scrolls (15 rows): no row text under the scroll bar.
void ScrollBar(const ScreenRecoveryUI& ui, const Page& p, std::vector<art::Hit>& found) {
  if (std::string(p.name) != "settings") return;
  for (const auto& s : ui.spans)
    if (s.y >= kPageTop && s.y < kActivityTop && s.r > theme::kScrollBarLeft - 8)
      found.push_back({ "scrollbar", s.text, { s.x, s.y, s.r - s.x, s.h ? s.h : 40 } });
  // No raw id where a name exists: the Theme row names the theme.
  const std::string id = ui.theme_.id, name = ui.theme_.is_default() ? "Default" : ui.theme_.name;
  bool named = false;
  for (const auto& s : ui.spans) {
    if (id != name && s.text.find(id) != std::string::npos) found.push_back({ "rawid", s.text, { s.x, s.y, s.r - s.x, 40 } });
    named |= s.text == name || s.text.find(name) != std::string::npos;
  }
  if (!named) found.push_back({ "rawid", "no row shows " + name, { 0, kPageTop, 1080, 100 } });
}

// Advanced footer: the build lines are never cut; they wrap at " | " instead.
// Returns the hits for this theme (OLD_FOOTER=1 measures the old one-line footer).
int FooterCut(const ScreenRecoveryUI& ui, const std::string& id) {
  const std::vector<std::string> parts{ "Version 24.0 (20261219)", "Product name - a52sxq" };
  const int px = 1080 - 2 * (40 + 24);
  // Fixed font: the phone's 18x32 (fonts/18x32.png; the mock's 20 px is wider).
  auto w = [&](const std::string& s) { return ui.body_font_w_ ? ui.BW(s) : static_cast<int>(s.size()) * 18; };
  std::vector<std::string> lines = theme::FooterLines(parts, px, w);
  if (getenv("OLD_FOOTER")) lines = { parts[0] + "  |  " + parts[1] };
  int hits = 0;
  for (const auto& l : lines)
    if (w(l) > px) {
      fprintf(stderr, "art %s advanced-footer: cut \"%s\" (%d > %d px)\n", id.c_str(), l.c_str(), w(l), px);
      ++hits;
    }
  return hits;
}

// Page headings: a wrapped heading of three or more words never ends on one word.
int HeadingOrphans(ScreenRecoveryUI& ui, const std::string& id, const std::vector<std::string>& headers) {
  int hits = 0;
  for (const auto& h : headers) {
    if (std::count(h.begin(), h.end(), ' ') < 2 || h.find("  -  ") != std::string::npos) continue;
    ui.spans.clear();
    const std::string keep = ui.page_name_;
    ui.page_name_.clear();
    ui.DrawPageHeadings(64, kPageTop, { h });
    ui.page_name_ = keep;
    const std::string last = h.substr(h.rfind(' ') + 1);
    if (ui.spans.size() >= 2 && ui.spans.back().text == last && last.size() <= 12) {
      fprintf(stderr, "art %s heading: orphan \"%s\" in \"%s\"\n", id.c_str(), ui.spans.back().text.c_str(), h.c_str());
      ++hits;
    }
  }
  return hits;
}

// Console rows: a word is split mid-way only when it has no break point
// (space or = / , : ; _ . -) in the row before the split.
int ConsoleSplits(const std::string& id, const std::string& log, int cols) {
  std::ifstream f(log);
  std::stringstream ss;
  ss << f.rdbuf();
  std::vector<ConsoleRow> rows;
  ParseConsole(ss.str(), cols, rows);
  int hits = 0;
  for (size_t i = 1; i < rows.size(); ++i) {
    if (rows[i].first || rows[i - 1].text.empty() || rows[i].text.empty()) continue;
    const std::string& a = rows[i - 1].text;
    if (!isalnum(static_cast<unsigned char>(a.back())) || !isalnum(static_cast<unsigned char>(rows[i].text[0]))) continue;
    if (a.find_first_of(" =/,:;_.-", a.size() / 3) == std::string::npos) continue;  // unbreakable
    // Split at a space in the log: not inside a word.
    const std::string joined = a.substr(a.size() - std::min<size_t>(a.size(), 6)) + rows[i].text.substr(0, 6);
    if (ss.str().find(joined) == std::string::npos) continue;
    fprintf(stderr, "art %s console: split \"%s|%s\" (%d cols)\n", id.c_str(), a.c_str(), rows[i].text.c_str(), cols);
    ++hits;
  }
  return hits;
}

// Console parsing: timestamps gone, prefixes become kinds, repeats collapse,
// wrapped rows keep the kind and carry a hanging indent.
void console_rules() {
  std::vector<ConsoleRow> r;
  ParseConsole("[   12.345678] I:Reading fstab\n[    0.731] W:low battery\nE:boom\n"
               "about to run program x\nabout to run program x\nabout to run program x\n"
               "Kernel check: Switching to 5.4 is unsafe.\nInstalling update...\n"
               "E:" + std::string(70, 'a') + " tail\nOne UI 9.0One UI 9.0\n", 30, r);
  std::vector<ConsoleRow> f;  // first rows only
  for (auto& row : r) {
    if (row.first) f.push_back(row);
    else assert(row.kind == f.back().kind && row.text.size() <= 28);
  }
  assert(f.size() == 8);
  assert(f[0].text == "Reading fstab" && f[0].kind == ConsoleRow::kNoise);
  assert(f[1].text == "low battery" && f[1].kind == ConsoleRow::kWarn);
  assert(f[2].text == "boom" && f[2].kind == ConsoleRow::kError);
  assert(f[3].kind == ConsoleRow::kNoise && f[3].repeat == 3);
  assert(f[4].kind == ConsoleRow::kStep);
  assert(f[5].kind == ConsoleRow::kStep && f[5].text == "Installing update...");
  assert(f[6].kind == ConsoleRow::kError && f[6].text.size() <= 26);
  assert(f[7].text == "One UI 9.0");
  for (auto& row : r) assert(row.text.find('[') == std::string::npos);
  // The verifier's signature hex dump stays in the log file: one short row here.
  r.clear();
  ParseConsole("signature (offset: 6be, length: 6aa): " + std::string(3400, 'a') + "\nwhole-file signature verified\n", 40, r);
  size_t first_rows = 0;
  for (auto& row : r) first_rows += row.first;
  assert(first_rows == 2 && r.size() <= 4);
  assert(r[0].text.find("bytes of hex: in the log file") != std::string::npos || r.size() > 1);
}

// Repeating a line may add a badge but cannot repaint any of its text cells.
static int RepeatOverlap(ScreenRecoveryUI& ui, const std::string& id) {
  const int cols = console_layout::Columns(ui.mono_w_);
  const std::string message = "L" + std::string(cols - 5, 'W') + "\n";
  auto draw = [&](int count) {
    std::string log;
    for (int i = 0; i < count; ++i) log += message;
    ParseConsole(log, cols, ui.console_lines_);
    assert(ui.console_lines_.front().repeat == count);
    ui.console_cols_ = cols;
    ui.console_read_at_ = now() + 10;
    ui.console_px_ = 0;
    gr_color(0, 0, 0, 255);
    cairo_paint(ctx);
    ui.DrawConsoleCard();
    ui.DrawConsole();
    auto* surface = cairo_get_target(ctx);
    cairo_surface_flush(surface);
    auto* pixels = cairo_image_surface_get_data(surface);
    const int stride = cairo_image_surface_get_stride(surface);
    const int end = console_layout::kTextX + ui.console_lines_.front().text.size() * ui.mono_w_;
    std::pair<std::vector<unsigned char>, std::vector<unsigned char>> row;
    for (int y = kPageTop + 84; y < kActivityTop - 54; ++y) {
      auto* line = pixels + y * stride;
      row.first.insert(row.first.end(), line + (end - ui.mono_w_) * 4, line + end * 4);
      row.second.insert(row.second.end(), line + end * 4, line + console_layout::kTextR * 4);
    }
    return row;
  };
  auto single = draw(1);
  int hits = 0;
  for (int n : {2, 99, 100, 999}) {
    auto repeated = draw(n);
    assert(single.second != repeated.second);
    if (single.first != repeated.first) {
      fprintf(stderr, "%s: x%d badge overwrites LOG\n", id.empty() ? "default" : id.c_str(), n);
      ++hits;
    }
  }
  ui.console_lines_.clear();
  ui.console_read_at_ = 0;
  return hits;
}

int main(int argc, char** argv) {
  assert(argc > 1);
  Surface buffer(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buffer.get());
  ScreenRecoveryUI ui;
  ui.home.dashboard = false;
  assert(ui.Styled() && !ui.HasDashboard());
  std::vector<Page> pages{
      {"install", {"Install update"}, {"Apply from ADB", "Choose from SD card", "Choose from internal storage"}},
      {"install-file", {"Choose a package to install:", "/sdcard"}, {"../", "Download/", "oneui9-9.3.228.zip", "magisk.zip"}, {}, 2},
      {"install-confirm", {"Signature verification failed", "Install anyway?"}, {"No", "Yes"}, {}, 0},
      {"sideload", {"Now send the package you want to apply", "to the device with \"adb sideload <filename>\"..."}, {"Cancel sideload"}},
      {"install-log", {}, {}, {"Supported API: 3", "Finding update package...", "Opening update package...", "Verifying update package...", "Update package verification took 2.1 s (result 0).", "Installing update...", "Install completed with status 0."}},
      {"install-progress", {}, {}, {}, 0, false, Panel::Installing, 42},
      {"install-done", {}, {}, {}, 0, false, Panel::Installed, 100},
      // Wording from ui_strings.h, the same as the device menus.
      {"wipe", {ui_strings::kWipeHeader}, {ui_strings::kWipeDataRow, ui_strings::kWipeCacheRow, ui_strings::kWipeSystemRow}},
      {"wipe-confirm", ui_strings::Headers(ui_strings::kFormatData), ui_strings::Items(ui_strings::kFormatData), {}, 1},
      {"wipe-system-confirm", ui_strings::Headers(ui_strings::kFormatSystem), ui_strings::Items(ui_strings::kFormatSystem), {}, 0},
      {"wipe-longpress", ui_strings::Headers(ui_strings::kFormatData), ui_strings::Items(ui_strings::kFormatData), {}, 1, true},
      {"mount", {"Mount  -  2 of 8 mounted", "Mounted /mnt/vendor"},
       {"[ON]  System          /mnt/system", "[ON]  Vendor          /mnt/vendor", "[  ]  Product         /mnt/product",
        "[  ]  ODM             /mnt/odm", "[  ]  Data            /data", "[  ]  Cache           /cache",
        "[  ]  SD card         /mnt/media_rw/3A1B-0F21", "[  ]  EFS (read-only) /mnt/efs"}, {}, 1},
      {"console", {}, {}, {}, 0, false, Panel::Ready, -1, "tests/custom/fakeroot/ready", true},
      {"startup-touch", {"Install update"}, {"Apply from ADB", "Choose from SD card"}, {}, 0, false, Panel::Touch, -1, "tests/custom/fakeroot/touch"},
      {"startup-decrypt", {"Install update"}, {"Apply from ADB", "Choose from SD card"}, {}, 0, false, Panel::Decrypting, -1, "tests/custom/fakeroot/decrypt", false, true},
      {"advanced", {"Advanced"}, {"Settings", "Terminal", "Enter fastboot", "Activity logs", "Run graphics test", "Run locale test", "Enter rescue", "Power off"}},
      {"settings", {"Settings", "ADB is running until the next boot"}, {"Theme             Brutalist", "Clock             24-hour", "Brightness        80%", "ADB               Off", "Vibrate           On"}, {}, 2},
      {"reboot", {"Reboot"}, {"Reboot system now", "Recovery", "Bootloader", "Power off"}},
      {"back-selected", {"Reboot"}, {"Reboot system now", "Recovery"}, {}, -1},
      {"logs", {}, {}, {"[    0.000] Starting recovery", "[    0.120] locale is [en-US]", "[    1.402] mounted /metadata", "...", "Left: prev | Center: close | Right: next  42%"}},
      {"error", {}, {}, {"E:Error in /sideload/package.zip (status 1)", "Installation aborted."}, 0, false, Panel::Failed},
  };
  pages.push_back({"mount-select", {"Mount  -  7 of 8 mounted", "Select a partition to mount or unmount it"},
                   {"[ON]  System          /mnt/system", "[  ]  EFS (read-only) /mnt/efs"}, {}, 0});
  const std::string zip = "K4_UN1CA_9.3.229-9367febc_20261218_a52sxq-sign.zip";
  pages.push_back({"worst-files", {"Choose a package to install:", "/sdcard/Download/very/deep/folder/for/testing/long/paths"},
                   {"../", "a-folder-with-a-really-long-name-for-testing/", zip, "magisk-v28.1-release-arm64-v8a.zip"}, {}, 2});
  pages.push_back({"worst-mount", {"Mount  -  3 of 9 mounted", "E:Failed to mount /mnt/media_rw/3A1B-0F21: Invalid argument (errno 22)"},
                   {"[ON]  System          /mnt/system", "[  ]  SD card         /mnt/media_rw/3A1B-0F21",
                    "[ON]  SanDisk Extreme Pro 256GB/mnt/media_rw/ABCD-1234-EF56-7890", "[  ]  EFS (read-only) /mnt/efs"}, {}, 1});
  pages.push_back({"worst-confirm", {"Signature verification failed for " + zip, "Install anyway?"},
                   {"No", "Yes - install " + zip}, {}, 1});
  pages.push_back({"worst-error", {}, {}, {"E:Error in /data/" + zip + " (status 1): Kernel check stopped this update.", "Installation aborted."}, 0, false, Panel::Failed});
  Page flash{"console-flash"};
  flash.console = true;
  flash.log_file = "tests/custom/fakeroot/flash.log";
  pages.push_back(flash);
  flash.name = "console-scrolled";
  flash.scroll_px = 9 * 46 + 17;
  pages.push_back(flash);
  // The real install, result and sideload pages, from the code that builds them.
  {
    using namespace install_ux;
    const std::string longzip = "lineage-23.0-20261219-UNOFFICIAL-a52sxq-signed-with-a-long-tail.zip";
    Pick dir{ "Download", true }, z{ longzip }, img{ "boot.img" };
    pages.push_back({"ux-picker", {"Install: choose a zip or image", "/sdcard/Download"},
                     {"Close", "> Internal storage", "> SD card", "> Root (/)", Label(dir), Label(z), Label(img)}, {}, 5});
    pages.push_back({"ux-confirm", {"Install this zip?", longzip, "1.4 GB, 2026-12-19 10:00", "/sdcard/Download"},
                     {"Cancel", "Install"}, {}, 0});
    ImageTarget t{ "Recovery", "/dev/x",
                   "This replaces this recovery. The new one starts the next time you boot into recovery; "
                   "if it is broken you need download mode (Odin) to fix it." };
    pages.push_back({"ux-image", ImageConfirmHeaders("/sdcard/Download/boot.img", t), {"Cancel", "Write to Recovery"}, {}, 0});
    pages.push_back({"ux-failed", ResultHeaders(Outcome::kFailed, "Package is for product a52q but expected a52sxq"), ResultItems(), {}, 0, false, Panel::Failed});
    pages.push_back({"ux-installed", ResultHeaders(Outcome::kSuccess, ""), ResultItems(), {}, 0, false, Panel::Installed});
    pages.push_back({"ux-sideload", SideloadHeaders(Link::kLost), {"Cancel"}, {}, 0});
  }
  console_rules();
  // pages OUT [theme_id...]: every page in each theme too (renders in OUT/<id>/).
  std::vector<std::string> themes{ "" };
  for (int i = 2; i < argc; ++i) themes.push_back(argv[i]);
  int badge_hits = 0;
  int overflow = 0;
  for (const auto& id : themes) {
  if (id.empty()) {
    assert(LoadThemeHost(ui, "themes/default", "default"));
  } else {
    assert(LoadThemeHost(ui, "themes/" + id, id));
    mkdir((std::string(argv[1]) + "/" + id).c_str(), 0755);
  }
  badge_hits += RepeatOverlap(ui, id);
  for (auto& p : pages) {
    ui.rows_scroll_ = std::string(p.name) == "settings";
    if (ui.rows_scroll_) {
      // The real rows: the Theme row shows this theme's name (custom_settings::ThemeLabel).
      g_theme_names[ui.theme_.id] = ui.theme_.is_default() ? "Default" : ui.theme_.name;
      custom_settings::Settings s;
      s.theme = ui.theme_.id;
      const auto rows = custom_settings::Rows(s, true);
      p.items.assign(rows.begin() + custom_settings::kBright, rows.begin() + custom_settings::kAdb + 1);
    }
    // Art check (contrast, decor, side margin, clip) on the glyph-free frame.
    no_text = true; draw(ui, p); no_text = false;
    {
      Surface bare(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
      cairo_surface_flush(buffer.get());
      cairo_t* c = cairo_create(bare.get()); cairo_set_source_surface(c, buffer.get(), 0, 0); cairo_paint(c); cairo_destroy(c);
      const auto spans = ui.spans;
      draw(ui, p);
      CheckPanel(ui, p);
      auto found = art::Check(bare.get(), spans, {}, buffer.get());
      Headline(ui, p, bare.get(), found);
      PillRow(ui, p, found);
      ScrollBar(ui, p, found);
      // A finished install says so: no step text left over from the work.
      if (p.panel == Panel::Installed)
        for (const auto& sp : spans)
          if (sp.text.find("nstalling") != std::string::npos) found.push_back({ "stale", sp.text, art::InkBox(sp) });
      art::Report(buffer.get(), found, id.empty() ? "default" : id, std::string("pages-") + p.name);
    }
    // No text may run past the right edge of the innermost card it starts in.
    for (auto& s : ui.spans) {
      const Box* in = nullptr;
      for (auto& c : cards)
        if (s.x >= c.l && s.x < c.r && s.y >= c.t && s.y < c.b && (!in || c.r - c.l <= in->r - in->l)) in = &c;
      const int limit = in ? in->r - 8 : 1080 - 16;
      if (s.r > limit) {
        fprintf(stderr, "%s %s: text past its card by %d px: \"%s\"\n", id.c_str(), p.name, s.r - limit, s.text.c_str());
        ++overflow;
      }
    }
    {
      auto targets = corners::PageTargets();
      for (size_t i = p.console ? 3 : 2; i < cards.size(); ++i)
        targets.push_back({ "row", { cards[i].l, cards[i].t, cards[i].r - cards[i].l, cards[i].b - cards[i].t } });
      corners::Check(ui, buffer.get(), id, std::string("pages-") + p.name, targets, true);
    }
    cairo_surface_flush(buffer.get());
    auto data = cairo_image_surface_get_data(buffer.get());
    for (int y = 32; y < 88; y++)
      for (int x = 512; x < 568; x++) {
        const auto px = data + y * cairo_image_surface_get_stride(buffer.get()) + x * 4;
        assert(!px[0] && !px[1] && !px[2]);
      }
    std::string out = std::string(argv[1]) + "/" + (id.empty() ? "" : id + "/pages-") + p.name + ".png";
    assert(!cairo_surface_write_to_png(buffer.get(), out.c_str()));
  }
  }
  // Footer, headings and console wrap per theme (sweep: every theme, every log).
  {
    int footer = 0, orphans = 0, splits = 0;
    std::vector<std::string> logs{ "tests/custom/fakeroot/console.log", "tests/custom/fakeroot/flash.log", "tests/custom/fakeroot/installer.log" };
    if (const char* extra = getenv("CONSOLE_LOGS"))
      for (std::string s = extra; !s.empty();) {
        const size_t c = s.find(':');
        logs.push_back(s.substr(0, c));
        s = c == std::string::npos ? "" : s.substr(c + 1);
      }
    for (const auto& id : themes) {
      assert(LoadThemeHost(ui, id.empty() ? "themes/default" : "themes/" + id, id.empty() ? "default" : id));
      const std::string name = id.empty() ? "default" : id;
      footer += FooterCut(ui, name);
      for (auto& p : pages) orphans += HeadingOrphans(ui, name, p.headers);
      // The console page and the console-tail panels wrap at these widths.
      const int cw = std::max(ui.char_width_, ui.mono_w_), tw = std::max(1, ui.TCW());
      for (const auto& log : logs)
        for (int cols : { (1080 - 2 * 56) / cw, (976 - 40) / tw, (1032 - 80) / tw }) splits += ConsoleSplits(name, log, cols);
    }
    printf("wrap check: footer cut %d, heading orphans %d, console splits %d\n", footer, orphans, splits);
    if (footer + orphans + splits && !getenv("WRAP_REPORT_ONLY")) abort();
  }
  art::Summary();
  art::StrictExit();
  if (getenv("ART_STRICT") && art::Total("edge") + art::Total("contrast") + art::Total("clip") + art::Total("decor")) abort();
  fprintf(stderr, "repeat badges: %zu cases, %d hits\n", themes.size() * 4, badge_hits);
  assert(!badge_hits);
  assert(!overflow);
  if (corners::hits) {
    fprintf(stderr, "%ld boxes in the rounded corners or the camera hole\n", corners::hits);
    abort();
  }
  cairo_destroy(ctx);
}
