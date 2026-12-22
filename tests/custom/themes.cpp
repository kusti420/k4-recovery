// Every theme in themes/: parse, geometry, reachability, camera clearance,
// renders (home, working home, install, a sub page, console) and the draw
// budget of each frame type. Usage: themes [out_dir] [theme_id...]
#include "cpu_clock.h"
#include <chrono>
#include <functional>
#include <set>
#include <cstdio>
#include <dirent.h>
#include <fstream>
#include <sstream>
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include "mock_ui.h"

#include "theme_host.h"
#include "recovery_ui/ui_strings.h"
#include "corner_check.h"
#include "art_check.h"
#include "recovery_ui/read_small.h"

using theme::Overlap;

static void CheckGeometry(const theme::Theme& t) {
  const theme::Geometry g = theme::HomeGeometry(t);
  std::string why;
  if (!theme::Validate(g, &why)) {
    fprintf(stderr, "%s: %s\n", t.id.c_str(), why.c_str());
    abort();
  }
  {
    // The phone's check refuses a broken layout.
    theme::Theme bad = t;
    bad.layout = theme::Layout::GridTiles;
    bad.top = 2000;
    assert(!theme::Validate(theme::HomeGeometry(bad), nullptr));
    // ... and a panel that reaches into a rounded corner.
    bad = t;
    bad.activity_rect = { 0, 2040, 1080, 360 };
    std::string corner;
    if (theme::Validate(theme::HomeGeometry(bad), nullptr)) abort();
    theme::Validate(theme::HomeGeometry(bad), &corner);
    assert(!corner.empty());
  }
  std::vector<theme::Rect> all(g.item, g.item + 8);
  for (int i = 0; i < 8; ++i) {
    const auto& r = g.item[i];
    // On screen, below the status band, big enough for a finger.
    assert(r.x >= 0 && r.y >= theme::kStatusBand && r.x + r.w <= 1080 && r.y + r.h <= 2400);
    assert(r.w >= 96 && r.h >= 96);
    assert(theme::Hit(g, r.x + r.w / 2, r.y + r.h / 2) == i);
    for (int j = 0; j < i; ++j) assert(!Overlap(r, g.item[j]));
    assert(!Overlap(r, g.activity) && !Overlap(r, g.console));
  }
  assert(g.activity.y >= theme::kStatusBand && g.activity.y + g.activity.h <= 2400);
  assert(g.console.w >= 96 && g.console.h >= 60 && g.console.y + g.console.h <= 2400);
  assert(theme::Hit(g, g.console.x + g.console.w / 2, g.console.y + g.console.h / 2) == 9);
  if (g.console_inside) {
    assert(g.console.x >= g.activity.x && g.console.x + g.console.w <= g.activity.x + g.activity.w);
  } else {
    assert(!Overlap(g.console, g.activity));
  }
  // Some part of the Activity panel outside the console button hits it.
  bool act = false;
  for (int y = g.activity.y; y < g.activity.y + g.activity.h && !act; y += 8)
    for (int x = g.activity.x; x < g.activity.x + g.activity.w && !act; x += 8) act = theme::Hit(g, x, y) == 8;
  assert(act);
}

static Surface buffer;
static void Clear() { gr_color(0, 0, 0, 255); cairo_paint(ctx); }
static unsigned char* Px(int x, int y) {
  return cairo_image_surface_get_data(buffer.get()) + y * cairo_image_surface_get_stride(buffer.get()) + x * 4;
}
static void CheckCamera(const char* what) {
  cairo_surface_flush(buffer.get());
  for (int y = 32; y < 88; y++)
    for (int x = 512; x < 568; x++) {
      const auto p = Px(x, y);
      if (p[0] || p[1] || p[2]) {
        fprintf(stderr, "%s draws under the camera at %d,%d\n", what, x, y);
        abort();
      }
    }
}
static std::vector<unsigned char> Snap() {
  cairo_surface_flush(buffer.get());
  auto d = cairo_image_surface_get_data(buffer.get());
  return std::vector<unsigned char>(d, d + cairo_image_surface_get_stride(buffer.get()) * 2400);
}
static long Diff(const std::vector<unsigned char>& a, const std::vector<unsigned char>& b, const theme::Rect& r) {
  const int stride = cairo_image_surface_get_stride(buffer.get());
  long n = 0;
  for (int y = r.y; y < r.y + r.h; ++y)
    for (int x = r.x; x < r.x + r.w; ++x) n += memcmp(&a[y * stride + x * 4], &b[y * stride + x * 4], 3) != 0;
  return n;
}
static void Save(const std::string& out, const std::string& id, const char* name) {
  if (out.empty()) return;
  const std::string dir = out + "/" + id;
  mkdir(dir.c_str(), 0755);
  assert(!cairo_surface_write_to_png(buffer.get(), (dir + "/" + name + ".png").c_str()));
}

struct Cost { double ms; long px, blended, blit; };
static double worst_ms = 0, worst_bl = 0;
static std::string worst_ms_at, worst_bl_at;
template <typename F>
static Cost Bench(const std::string& id, const char* name, F draw) {
  fills = fill_px = blend_px = blit_px = 0;
  draw();
  Cost c{ 0, fill_px, blend_px, blit_px };
  // Best of five batches: a busy host must not fail a theme.
  c.ms = 1e9;
  for (int batch = 0; batch < 5; ++batch) {
    const int n = 6;
    SampleLoad();
    const double t0 = CpuMs();
    for (int i = 0; i < n; ++i) { ++frame; draw(); }
    c.ms = std::min(c.ms, (CpuMs() - t0) / n);
    SampleLoad();
  }
  printf("  %-13s %6.2f ms  %5.2f Mpx  %5.2f Mpx blended  %5.2f Mpx blit\n", name, c.ms, c.px / 1e6, c.blended / 1e6, c.blit / 1e6);
  if (c.ms > worst_ms) worst_ms = c.ms, worst_ms_at = id + " " + name;
  if (c.blended > worst_bl) worst_bl = c.blended, worst_bl_at = id + " " + name;
  if ((c.ms >= 8 && TimingQuiet()) || c.blended >= 200000) {
    fprintf(stderr, "%s %s over budget (8 ms, 0.2 Mpx blended)\n", id.c_str(), name);
    abort();
  }
  return c;
}

static void SubPage(ScreenRecoveryUI& ui) {
  // The Factory reset page as the phone draws it (draw_menu_and_text_buffer_locked).
  constexpr int kCharH = 48, kPad = kCharH, kSpacing = 8, kItemH = kCharH + 2 * kPad;
  const std::vector<std::string> headers{ "Factory reset" };
  const std::vector<std::string> items{ ui_strings::kWipeDataRow, ui_strings::kWipeCacheRow, ui_strings::kWipeSystemRow };
  ui.page_name_ = ScreenRecoveryUI::PageNameOf(headers);
  ui.page_items_ = items;
  ui.DrawBackdrop();
  ui.DrawPageHeader(true, false);
  const int x = 40 + 24;
  int y = 420;
  if (!ui.theme_.is_default()) {
    y += ui.DrawPageHeadings(x, y, headers);
  } else {
    gr_color(0xff, 0x71, 0x4a, 255);
    ui.MenuText(x, y + kPad / 2, headers[0], false);
    y += kCharH + kPad;
  }
  y += 12;
  for (size_t i = 0; i < items.size(); ++i) {
    const int kind = i == 1 ? 3 : 0;
    if (ui.theme_.is_default()) ui.DrawCard(kPad + x, y, 1080 - (kPad + x) * 2, kItemH, kind);
    else ui.DrawRowThemed(kPad + x, y, 1080 - (kPad + x) * 2, kItemH, kind);
    ui.DrawMenuRow(kPad + x, y, 1080 - (kPad + x) * 2, kItemH, items[i], i == 1);
    y += kItemH + kSpacing;
  }
  ui.progressBarType = ScreenRecoveryUI::EMPTY; ui.op_ = {};
  ui.DrawActivity();
}


// Live overlap: no live element (progress bar or ring, spinner, fish, pulse,
// Activity bar) may cover a text box or another control in any state. Each
// page is drawn without glyphs through every state and animation phase; the
// pixels that change are the live area. A text box or a control that any of
// them reaches is a hit.
static long live_hits = 0;
static void LiveCheck(ScreenRecoveryUI& ui, const std::string& id, const char* page, bool home,
                      const std::function<void()>& draw) {
  struct State { int bar, icon; float p; const char* step; };
  const State states[] = {
    { ScreenRecoveryUI::EMPTY, ScreenRecoveryUI::EMPTY, 0, "" },
    { ScreenRecoveryUI::DETERMINATE, ScreenRecoveryUI::EMPTY, 0, "Verifying update package" },
    { ScreenRecoveryUI::DETERMINATE, ScreenRecoveryUI::EMPTY, .42f, "Installing system (2.1 / 6.0 GiB)" },
    { ScreenRecoveryUI::DETERMINATE, ScreenRecoveryUI::EMPTY, 1, "Installing system (6.0 / 6.0 GiB)" },
    { ScreenRecoveryUI::INDETERMINATE, ScreenRecoveryUI::EMPTY, 0, "Waiting for sideload" },
    { ScreenRecoveryUI::INDETERMINATE, ScreenRecoveryUI::ERASING, 0, "Formatting /data" },
    { ScreenRecoveryUI::EMPTY, ScreenRecoveryUI::ERROR, 0, "Installation aborted" },
  };
  const int stride = cairo_image_surface_get_stride(buffer.get());
  std::vector<unsigned char> first, live(1080 * 2400, 0);
  std::set<std::string> seen;
  const int frame0 = frame;
  for (const auto& st : states)
    for (int f = 0; f < 24; f += 6) {
      ui.progressBarType = st.bar, ui.current_icon_ = st.icon, ui.progress = st.p, ui.last_step_ = st.step;
      ui.op_ = {};
      if (st.bar != ScreenRecoveryUI::EMPTY) ui.op_.Begin(st.icon == ScreenRecoveryUI::ERASING ? operation::Kind::kWipe : operation::Kind::kInstall, "rom.zip", 0), ui.op_.Progress(static_cast<int>(st.p * 100)), ui.op_.Step(st.step);
      frame = frame0 + f;
      ui.spans.clear(); ui.icons.clear();
      no_text = true; Clear(); draw(); no_text = false;
      {
        // Text on a busy ground in this state or phase.
        Surface bare(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
        cairo_surface_flush(buffer.get());
        cairo_t* c = cairo_create(bare.get()); cairo_set_source_surface(c, buffer.get(), 0, 0); cairo_paint(c); cairo_destroy(c);
        for (const auto& h : art::Check(bare.get(), ui.spans, {}))
          if (h.kind == "decor" || h.kind == "contrast") {
            const std::string key = h.what + "@" + std::to_string(h.box.x) + "," + std::to_string(h.box.y);
            if (!seen.insert(key).second) continue;
            ++live_hits;
            if (art::Strict(id)) ++art::strict_hits;
            fprintf(stderr, "live %s %s [%s %d%%]: text on a busy or moving ground \"%s\" at %d,%d %dx%d\n", id.c_str(), page,
                    st.step, int(st.p * 100), h.what.c_str(), h.box.x, h.box.y, h.box.w, h.box.h);
          }
      }
      const auto snap = Snap();
      if (first.empty()) { first = snap; continue; }
      for (int y = 0; y < 2400; ++y)
        for (int x = 0; x < 1080; ++x)
          if (memcmp(&snap[y * stride + x * 4], &first[y * stride + x * 4], 3)) live[y * 1080 + x] = 1;
    }
  frame = frame0;
  ui.progressBarType = ScreenRecoveryUI::EMPTY, ui.current_icon_ = ScreenRecoveryUI::EMPTY, ui.progress = .5f; ui.op_ = {};
  ui.arbiter_ = {};  // frozen test clock: no hold left over from the states above
  ui.last_step_.clear();
  auto count = [&](const theme::Rect& r) {
    long n = 0;
    for (int y = std::max(0, r.y); y < std::min(2400, r.y + r.h); ++y)
      for (int x = std::max(0, r.x); x < std::min(1080, r.x + r.w); ++x) n += live[y * 1080 + x];
    return n;
  };
  if (home)
    for (int i = 0; i < 8; ++i)
      if (const long n = count(ui.geo_.item[i]); n > 0) {
        ++live_hits;
        if (art::Strict(id)) ++art::strict_hits;  // strict themes fail on this too
        fprintf(stderr, "live %s %s: moving element over action %d (%ld px)\n", id.c_str(), page, i + 1, n);
      }
}

static void RunTheme(ScreenRecoveryUI& ui, const std::string& dir, const std::string& id, const std::string& out) {
  printf("%s\n", id.c_str());
  assert(LoadThemeHost(ui, dir, id));
  CheckGeometry(ui.theme_);
  const theme::Geometry g = theme::HomeGeometry(ui.theme_);
  ui.home.dashboard = true;
  ui.progressBarType = ScreenRecoveryUI::EMPTY; ui.op_ = {};
  ui.current_icon_ = ScreenRecoveryUI::EMPTY;
  ui.last_step_.clear();
  ui.console_open_ = false;
  ui.console_log_ = "tests/custom/fakeroot/console.log";
  ui.console_read_at_ = 0;

  // Keys: every selection index 0..8 shows a visible highlight where it is.
  ui.home.sel = 0;
  ui.home.dashboard = true;
  LiveCheck(ui, id, "home", true, [&] { ui.DrawDashboard(); });
  ui.home.dashboard = false;
  LiveCheck(ui, id, "install", false, [&] { ui.DrawBackdrop(); ui.page_name_ = "Install"; ui.DrawPageHeader(false, false); ui.DrawInstallHero(); ui.DrawActivity(); });
  LiveCheck(ui, id, "page", false, [&] { SubPage(ui); });
  ui.console_open_ = true;
  LiveCheck(ui, id, "console", false, [&] { ui.console_read_at_ = 0; ui.DrawBackdrop(); ui.page_name_ = "Console"; ui.DrawPageHeader(true, false); ui.DrawConsole(); ui.DrawActivity(); });
  ui.console_open_ = false;
  ui.home.dashboard = true;
  auto corner = [&](const char* page, bool home, auto draw) {
    ui.spans.clear(); ui.icons.clear();
    Clear(); draw();
    corners::Check(ui, buffer.get(), id, page, home ? corners::HomeTargets(ui) : corners::PageTargets(), true);
    // Art check: the same frame without glyphs, then with them for the overlay.
    ui.spans.clear(); ui.icons.clear();
    no_text = true; Clear(); draw(); no_text = false;
    cairo_surface_flush(buffer.get());
    Surface bare(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
    { cairo_t* c = cairo_create(bare.get()); cairo_set_source_surface(c, buffer.get(), 0, 0); cairo_paint(c); cairo_destroy(c); }
    ui.spans.clear(); ui.icons.clear();
    Clear(); draw();
    const auto hits = art::Check(bare.get(), ui.spans, ui.icons, buffer.get());
    art::Report(buffer.get(), hits, id, page);
  };
  corner("home", true, [&] { ui.DrawDashboard(); });
  ui.home.sel = 3;
  corner("home-selected", true, [&] { ui.DrawDashboard(); });
  ui.home.sel = 8;
  corner("home-activity-selected", true, [&] { ui.DrawDashboard(); });
  ui.home.sel = 0;
  Clear(); ui.DrawDashboard(); CheckCamera("home");
  Save(out, id, "home");
  const auto base = Snap();
  for (int i = 1; i <= 8; ++i) {
    ui.home.sel = i;
    Clear(); ui.DrawDashboard();
    const auto r = i < 8 ? g.item[i] : g.activity;
    if (!Diff(base, Snap(), r)) {
      fprintf(stderr, "%s: selection %d is not visible\n", id.c_str(), i);
      abort();
    }
    if (i == 3) Save(out, id, "home-selected");
  }
  ui.home.sel = 0;
  Bench(id, "home", [&] { Clear(); ui.DrawDashboard(); });

  // Activity: a running step must change the panel (state, %, step, ADB).
  ui.progressBarType = ScreenRecoveryUI::DETERMINATE; ui.op_.Begin(operation::Kind::kInstall, "rom.zip", 0);
  ui.progress = .42f; ui.op_.Progress(static_cast<int>((.42f) * 100));
  ui.last_step_ = "Installing system (2.1 / 6.0 GiB)"; ui.op_.Step("Installing system (2.1 / 6.0 GiB)");
  corner("home-working", true, [&] { ui.DrawDashboard(); });
  Clear(); ui.DrawDashboard(); CheckCamera("working home");
  if (!Diff(base, Snap(), g.activity)) {
    fprintf(stderr, "%s: Activity does not show progress\n", id.c_str());
    abort();
  }
  Save(out, id, "home-working");
  Bench(id, "anim working", [&] { ui.anim_poll_at_ = 1e9; ui.DrawAnimationFrame(false); });

  ui.home.dashboard = false;
  ui.last_step_ = "Verifying update package"; ui.op_.Step("Verifying update package");
  Clear(); ui.DrawBackdrop(); ui.page_name_ = "Install"; ui.DrawPageHeader(false, false); ui.DrawInstallHero(); ui.DrawActivity();
  ui.last_step_ = "Installing system (2.1 / 6.0 GiB)"; ui.op_.Step("Installing system (2.1 / 6.0 GiB)");
  corner("install", false, [&] { ui.DrawBackdrop(); ui.page_name_ = "Install"; ui.DrawPageHeader(false, false); ui.DrawInstallHero(); ui.DrawActivity(); });
  Bench(id, "install", [&] { Clear(); ui.DrawBackdrop(); ui.page_name_ = "Install"; ui.DrawPageHeader(false, false); ui.DrawInstallHero(); ui.DrawActivity(); });
  CheckCamera("install");
  Save(out, id, "install");
  ui.progressBarType = ScreenRecoveryUI::INDETERMINATE; ui.op_.Begin(operation::Kind::kInstall, "rom.zip", 0);
  Clear(); ui.DrawBackdrop(); ui.page_name_ = "Install"; ui.DrawPageHeader(false, false); ui.DrawInstallHero(); ui.DrawActivity();
  Bench(id, "anim spinner", [&] { ui.anim_poll_at_ = 1e9; ui.DrawAnimationFrame(true); });

  ui.progressBarType = ScreenRecoveryUI::EMPTY; ui.op_ = {};
  corner("page", false, [&] { SubPage(ui); });
  Bench(id, "sub page", [&] { Clear(); SubPage(ui); });
  CheckCamera("sub page");
  Save(out, id, "page");

  ui.console_open_ = true;
  ui.console_read_at_ = 0;
  corner("console", false, [&] { ui.DrawBackdrop(); ui.page_name_ = "Console"; ui.DrawPageHeader(true, false); ui.DrawConsole(); ui.DrawActivity(); });
  ui.console_read_at_ = 0;
  Bench(id, "console", [&] { Clear(); ui.DrawBackdrop(); ui.page_name_ = "Console"; ui.DrawPageHeader(true, false); ui.DrawConsole(); ui.DrawActivity(); });
  CheckCamera("console");
  Save(out, id, "console");
  ui.console_open_ = false;

  // Home while a push or an unknown-length task pulses.
  ui.home.dashboard = true;
  ui.progressBarType = ScreenRecoveryUI::INDETERMINATE; ui.op_.Begin(operation::Kind::kInstall, "rom.zip", 0);
  corner("home-pulse", true, [&] { ui.DrawDashboard(); });
  Clear(); ui.DrawDashboard();
  Bench(id, "anim pulse", [&] { ui.anim_poll_at_ = 1e9; ui.DrawAnimationFrame(false); });
  CheckCamera("pulse");
  Save(out, id, "home-pulse");
  ui.progressBarType = ScreenRecoveryUI::EMPTY; ui.op_ = {};
  Clear(); ui.DrawDashboard();
  Bench(id, "anim idle", [&] { ui.anim_poll_at_ = 1e9; ui.DrawAnimationFrame(false); });
}

// For tools/themes/build.py: the layout table of a theme as JSON.
static int DumpGeometry(const char* conf) {
  std::ifstream f(conf);
  std::stringstream ss;
  ss << f.rdbuf();
  theme::Theme t;
  theme::Parse(ss.str(), &t);
  const theme::Geometry g = theme::HomeGeometry(t);
  auto r = [](const theme::Rect& x) { return "[" + std::to_string(x.x) + "," + std::to_string(x.y) + "," + std::to_string(x.w) + "," + std::to_string(x.h) + "]"; };
  std::string items;
  for (int i = 0; i < 8; ++i) items += (i ? "," : "") + r(g.item[i]);
  printf("{\"items\":[%s],\"activity\":%s,\"console\":%s,\"title\":%s,\"console_inside\":%s,\"page_activity\":%s,\"page_console\":%s}\n",
         items.c_str(), r(g.activity).c_str(), r(g.console).c_str(), r(g.title).c_str(), g.console_inside ? "true" : "false",
         r(theme::kPageActivity).c_str(), r(theme::kPageConsole).c_str());
  return 0;
}

// For tools/themes/build.py: the theme's idle home screen, full size, for
// its picker thumbnail. Usage: themes --thumb ID OUT.png
static int DumpHome(const std::string& id, const char* png) {
  buffer = Surface(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buffer.get());
  ScreenRecoveryUI ui;
  if (!LoadThemeHost(ui, id == "default" ? "themes/default" : "themes/" + id, id)) return 1;
  ui.home.dashboard = true;
  ui.home.sel = 0;
  ui.progressBarType = ScreenRecoveryUI::EMPTY; ui.op_ = {};
  ui.console_log_ = "tests/custom/fakeroot/console.log";
  Clear();
  ui.DrawDashboard();
  cairo_surface_flush(buffer.get());
  return cairo_surface_write_to_png(buffer.get(), png) ? 1 : 0;
}

// Colour values: exactly #rrggbb; ReadSmall: an over-long file fails, not cut.
static void CheckParsers() {
  theme::Rgb c{ 1, 2, 3 };
  assert(theme::ParseColor("#0a1B2c", &c) && c.r == 10 && c.g == 27 && c.b == 44);
  for (const char* bad : { "#-12345", "# 12345", "#0x1234", "#+12345", "#12345g", "012345", "#1234567" }) {
    c = { 1, 2, 3 };
    if (theme::ParseColor(bad, &c)) { fprintf(stderr, "ParseColor took '%s'\n", bad); abort(); }
  }
  char tmpl[] = "/tmp/readsmallXXXXXX";
  const int fd = mkstemp(tmpl);
  assert(fd >= 0);
  const std::string big(40000, 'x');
  assert(write(fd, big.data(), big.size()) == static_cast<ssize_t>(big.size()));
  close(fd);
  std::string text = "stale";
  if (ReadSmall(tmpl, &text)) { fprintf(stderr, "ReadSmall returned a cut file\n"); abort(); }
  assert(text.empty());
  assert(ReadSmall(tmpl, &text, 65536) && text == big);
  unlink(tmpl);
  assert(!ReadSmall("/proc/self/mem", &text));  // read() fails: false, not ""
}

int main(int argc, char** argv) {
  if (argc == 3 && std::string(argv[1]) == "--geometry") return DumpGeometry(argv[2]);
  if (argc == 4 && std::string(argv[1]) == "--thumb") return DumpHome(argv[2], argv[3]);
  CheckParsers();
  const std::string out = argc > 1 ? argv[1] : "";
  setvbuf(stdout, nullptr, _IOLBF, 0);
  if (!out.empty()) mkdir(out.c_str(), 0755);
  // Boot runs LoadTheme("default") for the default theme too (its headline
  // type loads there), and after a saved theme that fails to load.
  for (const char* c : { "", "default" })
    assert(theme::BootThemes(c) == std::vector<std::string>{ "default" });
  assert((theme::BootThemes("brutalist-type") == std::vector<std::string>{ "brutalist-type", "default" }));
  buffer = Surface(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buffer.get());
  ScreenRecoveryUI ui;
  std::vector<std::string> ids;
  for (int i = 2; i < argc; ++i) ids.push_back(argv[i]);
  if (ids.empty()) {
    ids.push_back("default");
    DIR* d = opendir("themes");
    assert(d);
    std::vector<std::string> found;
    while (dirent* e = readdir(d))
      if (e->d_name[0] != '.' && access((std::string("themes/") + e->d_name + "/theme.conf").c_str(), R_OK) == 0)
        found.push_back(e->d_name);
    closedir(d);
    std::sort(found.begin(), found.end());
    ids.insert(ids.end(), found.begin(), found.end());
  }
  // A broken theme must not load.
  {
    theme::Theme t;
    assert(!theme::Parse("layout = spiral\naccent = #12\nradius = -4\n", &t));
    assert(t.errors.size() == 3);
  }
  // A phone whose /cache/k4recovery/theme names a theme that was dropped
  // (glassmorphism, neon-synthwave, and the timing tower
  // and magazine themes removed 2026-12-19) boots the default, as screen_ui.cpp does:
  // the load fails and leaves the UI as it was, then the default loads.
  for (const char* gone : { "glassmorphism", "neon-synthwave", "statusbar-activity", "single-column-list" }) {
    assert(LoadThemeHost(ui, "themes/terminal-cli", "terminal-cli"));
    assert(!LoadThemeHost(ui, std::string("themes/") + gone, gone));
    assert(ui.theme_.id == "terminal-cli");
    assert(LoadThemeHost(ui, "", "default"));
    assert(ui.theme_.id == "default" && !ui.home_img_ && !ui.theme_font_);
  }
  for (const auto& id : ids) RunTheme(ui, "themes/" + id, id, out);
  if (corners::hits) {
    fprintf(stderr, "%ld boxes in the rounded corners or the camera hole\n", corners::hits);
    abort();
  }
  art::Summary();
  art::StrictExit();
  printf("live overlap: %ld hits\n", live_hits);
  if (getenv("ART_STRICT") && live_hits) abort();
  if (getenv("ART_STRICT") && art::Total("decor") + art::Total("contrast") + art::Total("clip") + art::Total("grid") + art::Total("baseline")) abort();
  ReportTiming("themes");
  printf("%zu themes. Worst: %.2f ms (%s), %.3f Mpx blended (%s)\n", ids.size(), worst_ms, worst_ms_at.c_str(),
         worst_bl / 1e6, worst_bl_at.c_str());
  cairo_destroy(ctx);
}
