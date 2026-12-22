#include "theme_host.h"
#include "recovery_ui/lab_ui.h"
#include "../../recovery_ui/menu_rows.h"

struct MenuHost : ScreenRecoveryUI {
  struct Rows : Menu {
    int first = 0, offset = 0;
    bool IsMain() const { return false; }
    std::vector<std::string> TextHeaders() const { return {"Advanced"}; }
    int DisplayRows() const { return 6; }
    int ItemsCount() const { return dashboard ? 9 : 16; }
    int PixelOffset() const { return offset; }
    int ShownFrom() const { return first; }
    std::string TextItem(int i) { return dashboard ? Menu::TextItem(i) : "Action " + std::to_string(i); }
  } rows;
  Rows* menu_ = &rows;
  int menu_start_y_ = 0;
  int MenuItemHeight() const { return 3 * menu_char_height_; }
  int MenuItemSpacing() const { return 8; }
  bool ReaderWaiting() const { return false; }
  void DescribeHome(lab_ui::Page&);
  void DescribeConsole(lab_ui::Page&);
  void DescribeMenu(lab_ui::Page&);
};

#define ScreenRecoveryUI MenuHost
#include "../../recovery_ui/home_controls.inc"
#include "../../recovery_ui/menu_controls.inc"
#undef ScreenRecoveryUI

static void Save(const std::string& id, const std::string& state, const lab_ui::Page& page) {
  if (const char* out = getenv("MENU_OUT")) {
    std::ofstream file(std::string(out) + "/" + id + "-" + state + ".json");
    file << page.Json();
    assert(file.good());
  }
}

int main(int argc, char** argv) {
  assert(argc == 19);
  Surface fb(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(fb.get());
  int failures = 0, frames = 0;
  for (int i = 1; i < argc; ++i) {
    MenuHost ui;
    const std::string id = argv[i];
    assert(LoadThemeHost(ui, "themes/" + id, id) && ui.Styled());
    auto& rows = ui.rows;
    ui.home.sel = rows.sel = 6;
    ui.DrawDashboard();
    lab_ui::Page home;
    ui.DescribeHome(home);
    Save(id, "home", home);
    ui.home.dashboard = rows.dashboard = false;
    ui.page_name_ = "Advanced";
    for (int j = 0; j < 16; ++j) ui.page_items_.push_back(rows.TextItem(j));
    for (int first : {0, 5, 10}) {
      for (int offset : {0, 1, 76, 144, 151}) {
        if (first == 10 && offset) continue;
        rows.first = first;
        rows.offset = offset;
        rows.sel = offset == 76 ? -1 : first + 2;
        ui.DrawBackdrop();
        ui.DrawPageHeader(true, rows.sel == -1);
        const int top = kPageTop + 12 + ui.DrawPageHeadings(64, kPageTop, {"Advanced"});
        ui.menu_start_y_ = top;
        for (int j = 0; j <= 6 && j + first < 16; ++j) {
          const int y = top + j * 152 - offset;
          if (menu_rows::Visible(y, 144, top, top + 6 * 152))
            ui.DrawMenuRow(112, y, 856, 144, rows.TextItem(first + j), rows.sel == first + j);
        }
        ui.DrawActivity();
        lab_ui::Page page;
        ui.DescribeMenu(page);
        if (!offset) Save(id, first == 0 ? "top" : first == 5 ? "middle" : "end", page);
        bool ok = page.title == "Advanced" && page.more_above == (first || offset) &&
                  page.more_below == (first != 10) && page.controls.front().id == "back" &&
                  page.controls.front().selected == (rows.sel == -1) && page.controls.back().id == "console";
        // Compare every pixel to SelectMenu, including spacing and the last edge.
        for (int y = kPageTop; y < kActivityTop; ++y) {
          int hit = menu_rows::RowAt(y, top, 152, 144, offset, 6, 16 - first);
          int matches = 0;
          for (const auto& c : page.controls) {
            if (c.id.rfind("row:", 0) || y < c.y || y >= c.y + c.h) continue;
            ++matches;
            const int index = hit + first;
            ok &= c.id == "row:" + std::to_string(index) && c.label == rows.TextItem(index) &&
                  c.enabled && c.selected == (rows.sel == index) && c.x == 0 && c.w == 1080;
          }
          ok &= matches == (hit >= 0);
        }
        ++frames;
        failures += !ok;
      }
    }
  }
  cairo_destroy(ctx);
  printf("Menu controls: %d themes, %d frames, %d mismatches\n", argc - 1, frames, failures);
  return failures != 0;
}
