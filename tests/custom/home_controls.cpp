// Render, then resolve each advertised centre through the phone's input rules.
#include <set>

#include "recovery_ui/install_console.h"
#include "recovery_ui/lab_ui.h"
#include "theme_host.h"

static void CheckBounds(const lab_ui::Page& p) {
  std::set<std::string> ids;
  for (const auto& c : p.controls) {
    assert(!c.id.empty() && ids.insert(c.id).second && !c.label.empty());
    assert(c.x >= 0 && c.y >= 0 && c.w > 0 && c.h > 0 && c.x + c.w <= 1080 && c.y + c.h <= 2400);
  }
}

struct HostControls : ScreenRecoveryUI {
  bool waiting = false;
  bool ReaderWaiting() const { return waiting; }
  void DescribeHome(lab_ui::Page&);
  void DescribeConsole(lab_ui::Page&);
};
#define ScreenRecoveryUI HostControls
#include "../../recovery_ui/home_controls.inc"
#undef ScreenRecoveryUI

int main(int argc, char** argv) {
  assert(argc == 19);
  Surface screen(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(screen.get());
  std::set<std::string> seen;
  for (int k = 1; k < argc; ++k) {
    std::string id = argv[k];
    HostControls ui;
    assert(seen.insert(id).second && LoadThemeHost(ui, "themes/" + id, id));
    auto hit = [&](int x, int y) {
      if (ui.theme_.is_default()) return InConsoleButton(x, y) ? 9 : custom::hit(x, y);
      const auto g = theme::HomeGeometry(ui.theme_);
      return g.console.in(x, y) ? 9 : theme::Hit(g, x, y);
    };
    for (int sel = 0; sel < 9; ++sel) {
      ui.home.sel = sel;
      ui.DrawDashboard();
      lab_ui::Page p;
      ui.DescribeHome(p);
      CheckBounds(p);
      assert(p.title == "Home" && p.controls.size() == 10);
      for (int i = 0; i < 10; ++i) {
        const auto& c = p.controls[i];
        assert(hit(c.x + c.w / 2, c.y + c.h / 2) == i);
        assert(c.enabled && c.selected == (sel == i));
        assert(c.label == (i == 9 ? "Console" : ui.home.TextItem(i)));
      }
    }
    lab_ui::Page log;
    DescribeConsoleButton(log, ui.theme_, false, false);
    CheckBounds(log);
    const auto& button = log.controls.at(0);
    const int bx = button.x + button.w / 2, by = button.y + button.h / 2;
    assert(!button.selected && button.enabled && (ui.theme_.is_default() ? InConsoleButton(bx, by)
        : theme::PageConsoleOf(ui.theme_).in(bx, by)));
    ui.console_open_ = ui.install_console_ = true;
    ui.installer_out_.assign(150, "line");
    for (int state = 0; state < 3; ++state) {
      ui.console_px_ = state == 0 ? 0 : state == 1 ? 300 : 100000;
      ui.DrawConsole();
      ui.waiting = state == 2;
      lab_ui::Page p;
      ui.DescribeConsole(p);
      CheckBounds(p);
      assert(p.title == "Console" && p.more_above == (state != 2) && p.more_below == (state != 0));
      assert(p.controls.size() == (state ? 5u : 4u));
      for (const auto& c : p.controls) {
        using namespace install_console;
        const int x = c.x + c.w / 2, y = c.y + c.h / 2;
        Input in;
        in.touch = true;
        in.on_button = ui.theme_.is_default() ? InConsoleButton(x, y)
                                              : theme::PageConsoleOf(ui.theme_).in(x, y);
        in.on_back =
            x >= kBackX && x <= kBackX + kBackSize && y >= kBackY && y <= kBackY + kBackSize;
        in.on_pill = ui.console_pill_w_ && x >= ui.console_pill_x_ &&
                     x <= ui.console_pill_x_ + ui.console_pill_w_ && y >= ui.console_pill_y_ - 20 &&
                     y <= ui.console_pill_y_ + ui.console_pill_h_ + 20;
        in.in_page = y >= kPageTop && y < kActivityTop;
        in.upper = y < (kPageTop + kActivityTop) / 2;
        int delta = 0;
        const auto act = Decide(true, !ui.waiting, in, ui.console_rows_ - 2, &delta);
        if (c.id == "console")
          assert(c.selected && c.enabled && act == Act::kClose);
        else if (c.id == "back")
          assert(c.enabled == ui.waiting && act == (c.enabled ? Act::kClose : Act::kSwallow));
        else if (c.id == "console.latest")
          assert(c.enabled && act == Act::kJump);
        else if (c.id == "console.older")
          assert(c.enabled == p.more_above && act == Act::kScroll && delta > 0);
        else
          assert(c.id == "console.newer" && c.enabled == p.more_below && act == Act::kScroll &&
                 delta < 0);
      }
    }
    ui.install_console_ = ui.waiting = false;
    lab_ui::Page ordinary;
    ui.DescribeConsole(ordinary);
    assert(ordinary.controls[0].enabled);
    printf("%s: 9 home selections, console following/paused/oldest and normal back\n", id.c_str());
  }
  assert(seen.count("default"));
  cairo_destroy(ctx);
}
