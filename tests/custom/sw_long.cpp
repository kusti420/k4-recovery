// Long filenames in the real heading and menu row renderers. Run from the tree:
// g++ -fno-rtti -Irecovery_ui/include -std=c++17 tests/custom/sw_long.cpp -o OUT/probe $(pkg-config --cflags --libs cairo)
// OUT/probe OUT (pre-existing directory for visual evidence)
#include <cassert>
#include <cstdio>
#include <set>
#include <dirent.h>
#include "theme_host.h"
#include "../../recovery_ui/menu_rows.h"
#include "recovery_ui/install_ux.h"

int main(int argc, char** argv) {
  using namespace install_ux;
  assert(argc == 2);
  std::set<std::string> themes{"default"};
  DIR* dir = opendir("themes");
  assert(dir);
  while (auto* entry = readdir(dir)) {
    const std::string id = entry->d_name;
    if (access(("themes/" + id + "/theme.conf").c_str(), R_OK) == 0) themes.insert(id);
  }
  closedir(dir);
  assert(themes.size() >= 18);
  Surface screen(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(screen.get());
  ScreenRecoveryUI ui;
  ui.home.dashboard = false;
  ui.console_log_ = "tests/custom/fakeroot/console.log";
  const std::string real = "K4_UN1CA_9.3.230-4254a232_20261219_a52sxq-sign.zip"; // white230.trace
  const std::string kernel = "K4_UN1CA_kernel_5.4.302-bone-machine-susfs_a52sxq.zip";
  const std::string wide = "WWW_MMW_EXPORT_WWW_MMW_EXPORT_WWW_MMW_EXPORT_WWW_MMW_EXPORT.zip";
  const std::string path = "/mnt/media_rw/3A1B-0F21/Download/OneUI9/" + real + ".backup";
  const std::string deep = path + "/" + std::string(200, 'a') + "/" + std::string(200, 'b');
  const std::string maxzip = std::string(251, 'W') + ".zip";
  const std::string img = std::string(251, 'M') + ".img";
  const ImageTarget target{"Recovery", "/dev/x", "This replaces this recovery. The new one starts the next time you boot into recovery; if it is broken you need download mode (Odin) to fix it."};
  struct Case { std::string id; std::vector<std::string> headers, items; };
  std::vector<Case> cases;
  for (const auto& file : {real, kernel, wide, maxzip, img}) {
    const std::string id = file == real ? "real" : file == kernel ? "kernel" : file == wide ? "wide" : file == maxzip ? "max" : "img";
    cases.push_back({id + "-confirm", {file == img ? "Flash this image?" : "Install this zip?", file,
                     "1.4 GB, 2026-12-19 10:00", path}, {"Cancel", file == img ? "Choose partition" : "Install"}});
    cases.push_back({id + "-picker", {"Install: choose a zip or image", path}, {Label(Pick{file, false}), Label(Pick{file, true})}});
  }
  cases.push_back({"image-target", ImageConfirmHeaders(img, target), {"Cancel", "Write to Recovery"}});
  cases.push_back({"deep", {"Install this zip?", maxzip, "1.4 GB, 2026-12-19 10:00", deep}, {"Cancel", "Install"}});
  cases.push_back({"error", ResultHeaders(Outcome::kFailed, "Error installing " + path + "/" + maxzip), ResultItems()});
  cases.push_back({"deep-picker", {"Install: choose a zip or image", deep + "/" + std::string(240, 'c')},
                   {"Close", Label(Pick{real, false}), "Boot", "Recovery", "Other", "Next", "Last", "Back", "Done", "Quit"}});
  cases.push_back({"partition", {"Flash image: choose the partition", deep + "/" + img},
                   {"Cancel", "Boot", "Recovery"}});
  int frames = 0, hits = 0;
  for (const auto& id : themes) {
    assert(LoadThemeHost(ui, "themes/" + id, id));
    for (const auto& c : cases) {
      ui.spans.clear();
      ui.rows_scroll_ = false;
      ui.page_name_ = ScreenRecoveryUI::PageNameOf(c.headers);
      ui.page_items_ = c.items;
      gr_color(0,0,0,255); cairo_paint(ctx);
      ui.DrawBackdrop();
      ui.DrawPageHeader(true, false);
      const size_t start = ui.spans.size();
      const int top = kPageTop + ui.DrawPageHeadings(64, kPageTop, c.headers) + 12;
      const int bottom = kActivityTop - ui.char_height_ - 24;
      int edge = 0, overlap = 0;
      std::string printed;
      for (size_t j = start; j < ui.spans.size(); ++j) {
        edge = std::max(edge, ui.spans[j].r - (1080 - 64));
        printed += ui.spans[j].text;
      }
      // A height fix must not hide a warning, the confirmed filename, or the end of the path.
      bool missing = false;
      for (size_t j = 0; j < c.headers.size(); ++j) {
        if (j == 0 && !ui.page_name_.empty()) continue;
        auto wanted = c.headers[j];
        if (c.id == "partition" && j == 1) wanted = img;
        else if (!wanted.empty() && wanted[0] == '/' && wanted.size() > path.size()) wanted = wanted.substr(wanted.size() - 8);
        wanted.erase(std::remove(wanted.begin(), wanted.end(), ' '), wanted.end());
        auto flat = printed;
        flat.erase(std::remove(flat.begin(), flat.end(), ' '), flat.end());
        if (flat.find(wanted) == std::string::npos) missing = true;
      }
      const int pitch = 152, h = 144;
      const int visible = std::max(1, (bottom - top + 8) / pitch);
      const int count = static_cast<int>(c.items.size());
      ui.rows_scroll_ = visible < count;
      // The menu hides partial rows. Even mid-drag there must be a complete tap target.
      int blank = 0;
      if (ui.rows_scroll_) {
        for (int offset = 1; offset < pitch; ++offset) {
          const int center = top + pitch - offset + h / 2;
          if (menu_rows::RowAt(center, top, pitch, h, offset, visible, count) < 0) ++blank;
        }
      }
      for (int row = 0; row < visible && row < static_cast<int>(c.items.size()); ++row) {
        const int y = top + row * pitch;
        if (ui.theme_.is_default()) ui.DrawCard(112, y, 856, h, row == 0);
        else ui.DrawRowThemed(112, y, 856, h, row == 0);
        const size_t first = ui.spans.size();
        ui.DrawMenuRow(112, y, 856, h, c.items[row], row == 0);
        for (size_t j = first; j < ui.spans.size(); ++j) {
          const auto& a = ui.spans[j];
          edge = std::max(edge, a.r - 1080);
          for (size_t k = first; k < j; ++k) {
            const auto& b = ui.spans[k];
            if (a.y < b.y + b.h && b.y < a.y + a.h)
              overlap = std::max(overlap, std::min(a.r, b.r) - std::max(a.x, b.x));
          }
        }
      }
      ui.DrawActivity();
      ++frames;
      if (edge || overlap || top + h > bottom || missing || blank || (c.id == "partition" && visible < 3)) {
        printf("%s %s margin-overrun=%d overlap=%d missing=%d blank=%d visible=%d first-row-overrun=%d\n", id.c_str(), c.id.c_str(), edge, overlap, missing, blank, visible, std::max(0, top+h-bottom));
        ++hits;
      }
      if (id == "brutalist-type" || id == "default" || id == "timeline-stepper" || id == "e-ink-paper") {
        const auto dest = std::string(argv[1]) + "/" + id + "-" + c.id + ".png";
        assert(!cairo_surface_write_to_png(screen.get(), dest.c_str()));
      }
    }
  }
  assert(frames == static_cast<int>(cases.size() * themes.size()));
  printf("themes=%zu frames=%d hits=%d\n", themes.size(), frames, hits);
  cairo_destroy(ctx);
  return hits != 0;
}
