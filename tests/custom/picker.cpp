// Theme picker: gallery renders (top, scrolled), the preview with its bar,
// a missing thumbnail, keys only (open, move, preview, apply / cancel), touch,
// Cancel restores the previous theme, and the draw budget of each frame.
// Usage: picker OUT_DIR. Art checks strict for ART_STRICT_THEMES.
#include "cpu_clock.h"
#include <chrono>
#include <dirent.h>
#include <fstream>
#include <sstream>
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include "theme_host.h"
#include "corner_check.h"
#include "art_check.h"

using namespace theme_picker;
Surface buffer;

static std::vector<std::pair<std::string, std::string>> List() {
  std::vector<std::pair<std::string, std::string>> out{ { "default", "Default (Recovery)" } };
  std::vector<std::string> ids;
  DIR* d = opendir("themes");
  assert(d);
  while (dirent* e = readdir(d))
    if (e->d_name[0] != '.' && access((std::string("themes/") + e->d_name + "/theme.conf").c_str(), R_OK) == 0)
      ids.push_back(e->d_name);
  closedir(d);
  std::sort(ids.begin(), ids.end());
  for (const auto& id : ids) {
    std::ifstream f("themes/" + id + "/theme.conf");
    std::stringstream ss;
    ss << f.rdbuf();
    theme::Theme t;
    theme::Parse(ss.str(), &t);
    out.emplace_back(id, t.name.empty() ? id : t.name);
  }
  return out;
}

static bool Load(ScreenRecoveryUI& ui, const std::string& id) {
  return LoadThemeHost(ui, id == "default" ? "themes/default" : "themes/" + id, id);
}

static double worst_ms = 0, worst_bl = 0;

static void Frame(ScreenRecoveryUI& ui, const std::string& out, const std::string& id, const std::string& name) {
  ui.sys_root_ = "tests/custom/fakeroot/ready";
  ui.startup_next_ = 0;
  ui.progressBarType = ScreenRecoveryUI::EMPTY; ui.op_ = {};
  auto draw = [&] {
    ui.spans.clear();
    ui.icons.clear();
    gr_color(0, 0, 0, 255);
    cairo_paint(ctx);
    // The gallery sits on a sub page (Settings), never on home.
    static Menu page;
    page.dashboard = false;
    ui.menu_ = &page;
    ui.DrawThemePicker();
    ui.menu_ = &ui.home;
  };
  no_text = true;
  draw();
  no_text = false;
  Surface bare(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  cairo_surface_flush(buffer.get());
  cairo_t* c = cairo_create(bare.get());
  cairo_set_source_surface(c, buffer.get(), 0, 0);
  cairo_paint(c);
  cairo_destroy(c);
  const auto spans = ui.spans;
  // The host's first glyph loads fontconfig (~12 ms); the phone draws from
  // atlases. One untimed frame with glyphs first, then the timed one.
  static bool warm = false;
  if (!warm) draw(), warm = true;
  blend_px = 0;
  SampleLoad();
  const double t0 = CpuMs();
  draw();
  const double ms = (CpuMs() - t0);
  SampleLoad();
  worst_ms = std::max(worst_ms, ms);
  worst_bl = std::max(worst_bl, blend_px / 1e6);
  printf("%s %s: %.2f ms, %.3f Mpx blended\n", id.c_str(), name.c_str(), ms, blend_px / 1e6);
  art::Report(buffer.get(), art::Check(bare.get(), spans, {}, buffer.get()), id, name);
  auto targets = corners::PageTargets();
  if (ui.picker_->mode == Mode::Preview) {
    targets = { { "Cancel", { kCancelBtn.x, kCancelBtn.y, kCancelBtn.w, kCancelBtn.h } },
                { "Apply", { kApplyBtn.x, kApplyBtn.y, kApplyBtn.w, kApplyBtn.h } } };
  }
  corners::Check(ui, buffer.get(), id, name, targets, true);
  if (!out.empty()) {
    mkdir((out + "/" + id).c_str(), 0755);
    assert(!cairo_surface_write_to_png(buffer.get(), (out + "/" + id + "/" + name + ".png").c_str()));
  }
}

// What the phone's loop does with an action (ShowThemePicker), on the host.
struct Loop {
  ScreenRecoveryUI& ui;
  State& s;
  std::string original, saved_to;
  bool left = false;
  void Do(const Action& a) {
    switch (a.kind) {
      case Action::Preview: assert(Load(ui, s.themes[a.index].id)); break;
      case Action::Restore: assert(Load(ui, original)); break;
      case Action::Apply: assert(Load(ui, s.themes[a.index].id)); saved_to = ui.theme_.id; left = true; break;
      case Action::Leave: assert(Load(ui, original)); left = true; break;
      default: break;
    }
  }
};

int main(int argc, char** argv) {
  const std::string out = argc > 1 ? argv[1] : "";
  if (!out.empty()) mkdir(out.c_str(), 0755);
  buffer = Surface(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buffer.get());
  ScreenRecoveryUI ui;
  const auto list = List();
  const int view_bottom = ViewBottom(kActivityTop - ui.char_height_ - 16);

  // Renders: the gallery in the current theme, its preview, a missing thumb.
  for (const std::string id : { "brutalist-type", "default" }) {
    assert(Load(ui, id));
    State s = Make(list, id, view_bottom);
    ui.picker_ = &s;
    for (const auto& e : s.themes) ui.PickerThumb(e.id);  // as ShowThemePicker: decoded first
    s.scroll = 0;
    s.focus = 1;
    Frame(ui, out, id, "grid-top");
    s.scroll = s.MaxScroll() / 2;
    s.focus = static_cast<size_t>(s.scroll / kPitch) * 2 + 2;
    s.Clamp();
    Frame(ui, out, id, "grid-middle");
    s.scroll = s.MaxScroll();
    Frame(ui, out, id, "grid-bottom");
    // A missing thumbnail: the placeholder card with the name.
    ui.thumb_dir_ = "tests/custom/no-such-dir";
    ui.thumbs_.clear();
    for (const auto& e : s.themes) ui.PickerThumb(e.id);
    s.scroll = 0;
    Frame(ui, out, id, "grid-no-thumbs");
    ui.thumb_dir_ = "themes";
    ui.thumbs_.clear();
    for (const auto& e : s.themes) ui.PickerThumb(e.id);
    // Preview: the theme itself full screen with the bar.
    Action a = OnTap(s, kCol[0] + 20, s.Thumb(0).y + 100, false);
    assert(a.kind == Action::Preview && a.index == 0 && s.mode == Mode::Preview);
    s.mode = Mode::Preview;
    s.shown = s.saved;
    assert(Load(ui, id));
    Frame(ui, out, id, "preview");
    ui.picker_ = nullptr;
  }

  // Keys only: open on the saved theme, move, preview, switch, apply.
  {
    assert(Load(ui, "brutalist-type"));
    State s = Make(list, "brutalist-type", view_bottom);
    ui.picker_ = &s;
    Loop l{ ui, s, "brutalist-type" };
    assert(s.themes[s.focus].id == "brutalist-type" && s.mode == Mode::Grid);
    l.Do(OnKey(s, KEY_VOLUMEDOWN));
    l.Do(OnKey(s, KEY_VOLUMEDOWN));
    assert(s.focus == s.saved + 2 && ui.theme_.id == "brutalist-type");  // moving does not change the theme
    l.Do(OnKey(s, KEY_POWER));
    assert(s.mode == Mode::Preview && ui.theme_.id == s.themes[s.saved + 2].id);
    l.Do(OnKey(s, KEY_VOLUMEUP));  // volume switches theme while previewing
    assert(ui.theme_.id == s.themes[s.saved + 1].id && !l.left);
    l.Do(OnKey(s, KEY_POWER));     // power applies
    assert(l.left && l.saved_to == s.themes[s.saved + 1].id && ui.theme_.id == l.saved_to);
    // Focus stays on screen while moving to the end and back.
    State k = Make(list, "default", view_bottom);
    for (size_t i = 0; i < list.size() + 3; ++i) {
      OnKey(k, KEY_VOLUMEDOWN);
      const Box b = k.Thumb(k.focus);
      assert(b.y >= kTop && b.y + b.h + kNameGap + kNameH <= k.view_bottom);
    }
    assert(k.focus == list.size() - 1 && k.scroll == k.MaxScroll());
    ui.picker_ = nullptr;
  }

  // Cancel restores the previous theme: hold power in the preview, then
  // back out of the gallery; the Cancel button the same; nothing is saved.
  for (int how = 0; how < 3; ++how) {
    assert(Load(ui, "retro-crt"));
    State s = Make(list, "retro-crt", view_bottom);
    Loop l{ ui, s, "retro-crt" };
    l.Do(OnKey(s, KEY_VOLUMEDOWN));
    l.Do(OnKey(s, KEY_POWER));
    assert(ui.theme_.id != "retro-crt");
    if (how == 0) l.Do(OnKey(s, KEY_BACK));                                       // hold power
    else if (how == 1) l.Do(OnTap(s, kCancelBtn.x + 40, kCancelBtn.y + 40, false));  // Cancel button
    else l.Do(OnKey(s, KEY_ESC));
    assert(ui.theme_.id == "retro-crt" && s.mode == Mode::Grid && !l.left && l.saved_to.empty());
    l.Do(OnKey(s, KEY_BACK));  // leave the gallery
    assert(l.left && l.saved_to.empty() && ui.theme_.id == "retro-crt");
  }
  // A tap on Apply saves; on the back arrow leaves; drags scroll and clamp.
  {
    State s = Make(list, "default", view_bottom);
    assert(OnTap(s, 10, 10, true).kind == Action::Leave);
    assert(OnDrag(s, -500) && s.scroll == 500 && OnDrag(s, 100000) && s.scroll == 0);
    assert(!OnDrag(s, 100000));
    OnDrag(s, -100000);
    assert(s.scroll == s.MaxScroll());
    assert(Hit(s, kCol[1] + 5, kTop - 5) == -1);
    s.scroll = 0;
    assert(Hit(s, kCol[1] + 5, kTop + 20) == 1 && Hit(s, 20, kTop + 20) == -1);
    OnTap(s, kCol[1] + 5, kTop + 20, false);
    const Action a = OnTap(s, kApplyBtn.x + 10, kApplyBtn.y + 10, false);
    assert(a.kind == Action::Apply && a.index == 1);
  }

  art::Summary();
  art::StrictExit();
  if (corners::hits) {
    fprintf(stderr, "%ld boxes in the rounded corners or the camera hole\n", corners::hits);
    abort();
  }
  printf("picker worst: %.2f ms, %.3f Mpx blended\n", worst_ms, worst_bl);
  assert((worst_ms <= 8.0 || !TimingQuiet()) && worst_bl <= 0.2);
  ReportTiming("picker");  // every frame, the first one too (thumbnails decoded before it)
  cairo_destroy(ctx);
}
