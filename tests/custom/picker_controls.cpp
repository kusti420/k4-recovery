// Build with the same flags as picker.cpp. --move-row plants a stale hit box.
#include <filesystem>
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include "theme_host.h"

namespace lab_ui {
struct Control {
  std::string id, label;
  theme_picker::Box box;
  bool selected, enabled;
};
struct Page {
  std::string title;
  bool more_above = false, more_below = false;
  std::vector<Control> controls;
  void Add(std::string id, std::string label, int x, int y, int w, int h, bool selected, bool enabled) {
    controls.push_back({id, label, {x, y, w, h}, selected, enabled});
  }
};
}  // namespace lab_ui

struct PickerUI : ScreenRecoveryUI {
  void DescribePicker(lab_ui::Page& page);
};
#define ScreenRecoveryUI PickerUI
#include "../../recovery_ui/picker_controls.inc"
#undef ScreenRecoveryUI

using namespace theme_picker;

static bool Check(PickerUI& ui, bool move) {
  auto& s = *ui.picker_;
  ui.spans.clear();
  ui.icons.clear();
  ui.DrawThemePicker();
  lab_ui::Page page;
  ui.DescribePicker(page);
  if (s.mode == Mode::Preview) {
    assert(!page.more_above && !page.more_below && page.title == s.themes[s.shown].name);
    assert(page.controls.size() == 2);
    for (const auto& c : page.controls) {
      bool apply = c.id == "apply";
      assert(apply || c.id == "cancel");
      assert(c.enabled && !c.selected && c.label == (apply ? "Apply" : "Cancel"));
      auto copy = s;
      auto b = c.box;
      auto a = OnTap(copy, b.x + b.w / 2, b.y + b.h / 2, false);
      assert(a.kind == (apply ? Action::Apply : Action::Restore));
      assert(!apply || a.index == s.shown);
    }
    return true;
  }
  assert(page.title == "Theme" && page.more_above == (s.scroll > 0) &&
         page.more_below == (s.scroll < s.MaxScroll()));
  const auto& back = page.controls.at(0);
  assert(back.id == "back" && back.label == "Back" && back.enabled && !back.selected);
  assert(back.box.in(kBackX, kBackY) && back.box.in(kBackX + kBackSize, kBackY + kBackSize));
  if (move) page.controls.at(1).box.y += kPitch;
  for (size_t j = 1; j < page.controls.size(); ++j) {
    const auto& c = page.controls[j];
    auto b = c.box;
    auto copy = s;
    auto a = OnTap(copy, b.x + b.w / 2, b.y + b.h / 2, false);
    if (a.kind != Action::Preview || c.id != "theme:" + std::to_string(a.index)) return false;
    assert(c.enabled && c.selected == (s.focus == a.index) && c.label == s.themes[a.index].name);
  }
  // Sweep both columns at every scanline, including gaps and one-pixel slivers.
  for (int x : kCol) {
    for (int y = 0; y < 2400; ++y) {
      int i = Hit(s, x, y);
      int matches = 0;
      for (const auto& c : page.controls) {
        if (c.id == "back" || !c.box.in(x, y)) continue;
        assert(c.id == "theme:" + std::to_string(i) && c.box.x == x && c.box.w == kThumbW);
        ++matches;
      }
      assert(matches == (i >= 0));
    }
  }
  return true;
}

int main(int argc, char** argv) {
  bool move = argc == 2 && std::string(argv[1]) == "--move-row";
  Surface buffer(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buffer.get());
  PickerUI ui;
  Menu menu;
  menu.dashboard = false;
  ui.menu_ = &menu;
  ui.sys_root_ = "tests/custom/fakeroot/ready";
  ui.startup_next_ = 0;
  std::vector<std::pair<std::string, std::string>> list{{"default", "Default (Recovery)"}};
  for (auto& dir : std::filesystem::directory_iterator("themes")) {
    if (!exists(dir.path() / "theme.conf")) continue;
    std::string id = dir.path().filename();
    assert(LoadThemeHost(ui, dir.path(), id));
    list.emplace_back(id, ui.theme_.name.empty() ? id : ui.theme_.name);
  }
  std::sort(list.begin() + 1, list.end());
  assert(list.size() == 18);
  int failures = 0, frames = 0;
  for (const auto& entry : list) {
    assert(LoadThemeHost(ui, "themes/" + entry.first, entry.first));
    auto s = Make(list, entry.first, ViewBottom(kActivityTop - ui.char_height_ - 16));
    ui.picker_ = &s;
    for (const auto& theme : s.themes) ui.PickerThumb(theme.id);
    for (int scroll : {0, 16 + kThumbH + kNameGap + kNameH - 1, s.scroll, s.MaxScroll()}) {
      s.scroll = scroll;
      failures += !Check(ui, move);
      ++frames;
    }
    s.mode = Mode::Preview;
    failures += !Check(ui, move);
    ++frames;
    ui.picker_ = nullptr;
  }
  cairo_destroy(ctx);
  printf("%zu themes, %d rendered frames, %d mismatches\n", list.size(), frames, failures);
  return failures != 0;
}
