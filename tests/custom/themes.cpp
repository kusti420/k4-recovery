// Every theme in themes/: parse, geometry, reachability, camera clearance,
// renders (home, working home, install, a sub page, console) and the draw
// budget of each frame type. Usage: themes [out_dir] [theme_id...]
#include <chrono>
#include <cstdio>
#include <dirent.h>
#include <fstream>
#include <sstream>
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include "mock_ui.h"

static Surface LoadPng(const std::string& path) {
  Surface s(cairo_image_surface_create_from_png(path.c_str()), cairo_surface_destroy);
  if (cairo_surface_status(s.get())) return nullptr;
  return s;
}

// The host twin of ScreenRecoveryUI::LoadTheme.
static bool LoadThemeHost(ScreenRecoveryUI& ui, const std::string& dir, const std::string& id) {
  theme::Theme t;
  if (id != "default") {
    std::ifstream f(dir + "/theme.conf");
    std::stringstream ss;
    ss << f.rdbuf();
    if (!f || !theme::Parse(ss.str(), &t)) {
      for (auto& e : t.errors) fprintf(stderr, "%s: %s\n", id.c_str(), e.c_str());
      return false;
    }
    t.id = id;
    t.dir = dir;
  }
  ui.home_img_ = ui.home_sel_img_ = ui.page_img_ = ui.title_img_ = ui.theme_font_ = nullptr;
  if (!t.title_image.empty()) {
    ui.title_img_ = LoadPng(dir + "/" + t.title_image);
    if (!ui.title_img_ || cairo_image_surface_get_width(ui.title_img_.get()) > 1080 ||
        cairo_image_surface_get_height(ui.title_img_.get()) > 250) {
      fprintf(stderr, "%s: bad title image\n", id.c_str());
      return false;
    }
  }
  ui.theme_font_w_ = ui.theme_font_h_ = 0;
  for (auto [name, out] : { std::pair{ &t.home_image, &ui.home_img_ }, std::pair{ &t.home_sel_image, &ui.home_sel_img_ },
                            std::pair{ &t.page_image, &ui.page_img_ } }) {
    if (name->empty()) continue;
    *out = LoadPng(dir + "/" + *name);
    if (!*out || cairo_image_surface_get_width(out->get()) != 1080 || cairo_image_surface_get_height(out->get()) != 2400) {
      fprintf(stderr, "%s: %s missing or not 1080x2400\n", id.c_str(), name->c_str());
      return false;
    }
  }
  if (!t.font.empty()) {
    Surface png = LoadPng(dir + "/" + t.font);
    if (!png) return false;
    const int w = cairo_image_surface_get_width(png.get()), h = cairo_image_surface_get_height(png.get());
    Surface a8(cairo_image_surface_create(CAIRO_FORMAT_A8, w, h), cairo_surface_destroy);
    cairo_surface_flush(png.get());
    const unsigned char* src = cairo_image_surface_get_data(png.get());
    unsigned char* dst = cairo_image_surface_get_data(a8.get());
    const int ss = cairo_image_surface_get_stride(png.get()), ds = cairo_image_surface_get_stride(a8.get());
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) dst[y * ds + x] = src[y * ss + x * 4 + 1];
    cairo_surface_mark_dirty(a8.get());
    ui.theme_font_ = a8;
    ui.theme_font_w_ = w / 96;
    ui.theme_font_h_ = h / 2;
  }
  ui.theme_ = t;
  ui.geo_ = theme::HomeGeometry(t);
  ui.steps_.clear();
  return true;
}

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
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < n; ++i) { ++frame; draw(); }
    c.ms = std::min(c.ms, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / n);
  }
  printf("  %-13s %6.2f ms  %5.2f Mpx  %5.2f Mpx blended  %5.2f Mpx blit\n", name, c.ms, c.px / 1e6, c.blended / 1e6, c.blit / 1e6);
  if (c.ms > worst_ms) worst_ms = c.ms, worst_ms_at = id + " " + name;
  if (c.blended > worst_bl) worst_bl = c.blended, worst_bl_at = id + " " + name;
  if (c.ms >= 8 || c.blended >= 200000) {
    fprintf(stderr, "%s %s over budget (8 ms, 0.2 Mpx blended)\n", id.c_str(), name);
    abort();
  }
  return c;
}

static void SubPage(ScreenRecoveryUI& ui) {
  ui.DrawBackdrop();
  ui.DrawPageHeader(true, false);
  const char* items[] = { "Format data/factory reset", "Format cache partition", "Format system partition" };
  gr_color(ui.theme_.accent2.r, ui.theme_.accent2.g, ui.theme_.accent2.b, 255);
  ui.DrawTextLine(24, 444, "Factory reset", false);
  for (int i = 0; i < 3; ++i) {
    const int y = 552 + i * 152;
    ui.DrawCard(72, y, 936, 144, i == 1 ? 1 : 0);
    const auto c = i == 1 ? ui.theme_.ink : ui.theme_.text;
    gr_color(c.r, c.g, c.b, 255);
    ui.DrawTextLine(120, y + 52, items[i], false);
  }
  ui.progressBarType = ScreenRecoveryUI::EMPTY;
  ui.DrawActivity();
}

static void RunTheme(ScreenRecoveryUI& ui, const std::string& dir, const std::string& id, const std::string& out) {
  printf("%s\n", id.c_str());
  assert(LoadThemeHost(ui, dir, id));
  CheckGeometry(ui.theme_);
  const theme::Geometry g = theme::HomeGeometry(ui.theme_);
  ui.home.dashboard = true;
  ui.progressBarType = ScreenRecoveryUI::EMPTY;
  ui.current_icon_ = ScreenRecoveryUI::EMPTY;
  ui.last_step_.clear();
  ui.console_open_ = false;
  ui.console_log_ = "tests/custom/fakeroot/console.log";
  ui.console_read_at_ = 0;

  // Keys: every selection index 0..8 shows a visible highlight where it is.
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
  ui.progressBarType = ScreenRecoveryUI::DETERMINATE;
  ui.progress = .42f;
  ui.last_step_ = "Installing system (2.1 / 6.0 GiB)";
  Clear(); ui.DrawDashboard(); CheckCamera("working home");
  if (!Diff(base, Snap(), g.activity)) {
    fprintf(stderr, "%s: Activity does not show progress\n", id.c_str());
    abort();
  }
  Save(out, id, "home-working");
  Bench(id, "anim working", [&] { ui.anim_poll_at_ = 1e9; ui.DrawAnimationFrame(false); });

  ui.home.dashboard = false;
  ui.last_step_ = "Verifying update package";
  Clear(); ui.DrawBackdrop(); ui.DrawPageHeader(false, false); ui.DrawInstallHero(); ui.DrawActivity();
  ui.last_step_ = "Installing system (2.1 / 6.0 GiB)";
  Bench(id, "install", [&] { Clear(); ui.DrawBackdrop(); ui.DrawPageHeader(false, false); ui.DrawInstallHero(); ui.DrawActivity(); });
  CheckCamera("install");
  Save(out, id, "install");
  ui.progressBarType = ScreenRecoveryUI::INDETERMINATE;
  Clear(); ui.DrawBackdrop(); ui.DrawPageHeader(false, false); ui.DrawInstallHero(); ui.DrawActivity();
  Bench(id, "anim spinner", [&] { ui.anim_poll_at_ = 1e9; ui.DrawAnimationFrame(true); });

  ui.progressBarType = ScreenRecoveryUI::EMPTY;
  Bench(id, "sub page", [&] { Clear(); SubPage(ui); });
  CheckCamera("sub page");
  Save(out, id, "page");

  ui.console_open_ = true;
  ui.console_read_at_ = 0;
  Bench(id, "console", [&] { Clear(); ui.DrawBackdrop(); ui.DrawPageHeader(true, false); ui.DrawConsole(); ui.DrawActivity(); });
  CheckCamera("console");
  Save(out, id, "console");
  ui.console_open_ = false;

  // Home while a push or an unknown-length task pulses.
  ui.home.dashboard = true;
  ui.progressBarType = ScreenRecoveryUI::INDETERMINATE;
  Clear(); ui.DrawDashboard();
  Bench(id, "anim pulse", [&] { ui.anim_poll_at_ = 1e9; ui.DrawAnimationFrame(false); });
  CheckCamera("pulse");
  Save(out, id, "home-pulse");
  ui.progressBarType = ScreenRecoveryUI::EMPTY;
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

int main(int argc, char** argv) {
  if (argc == 3 && std::string(argv[1]) == "--geometry") return DumpGeometry(argv[2]);
  const std::string out = argc > 1 ? argv[1] : "";
  setvbuf(stdout, nullptr, _IOLBF, 0);
  if (!out.empty()) mkdir(out.c_str(), 0755);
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
  for (const auto& id : ids) RunTheme(ui, "themes/" + id, id, out);
  printf("%zu themes. Worst: %.2f ms (%s), %.3f Mpx blended (%s)\n", ids.size(), worst_ms, worst_ms_at.c_str(),
         worst_bl / 1e6, worst_bl_at.c_str());
  cairo_destroy(ctx);
}
