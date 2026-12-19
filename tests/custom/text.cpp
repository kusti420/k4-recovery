// Installer output (ui_print) in the console: the real 9.3 banner keeps its
// columns (every glyph column at the same x on every line), leading spaces and
// rules of '*' stay whole, nothing passes the card's text edge, and art that is
// too wide is cut with "..." rather than wrapped. Theme fonts do not change it.
#include <cstdio>
#include <fstream>
#include <sstream>
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include "mock_ui.h"

static std::vector<std::string> Lines(const char* path) {
  std::ifstream f(path);
  std::vector<std::string> out;
  for (std::string l; std::getline(f, l);) out.push_back(l);
  return out;
}

static void Check(ScreenRecoveryUI& ui, const std::vector<std::string>& log, const std::string& png) {
  gr_color(0, 0, 0, 255);
  cairo_paint(ctx);
  ui.spans.clear();
  ui.console_open_ = true;
  ui.console_log_ = "tests/custom/fakeroot/installer.log";
  ui.console_read_at_ = 0;
  ui.console_size_ = -1;
  ui.console_lines_.clear();
  ui.console_px_ = 0;
  ui.DrawBackdrop();
  ui.DrawPageHeader(true, false);
  ui.DrawConsole();
  ui.DrawActivity();
  int art_x = -1, art = 0;
  for (const std::string& want : log) {
    std::string w = want;
    while (!w.empty() && w.back() == ' ') w.pop_back();
    if (w.find_first_not_of(' ') == std::string::npos || w[0] == '[') continue;
    const ScreenRecoveryUI::Span* hit = nullptr;
    for (auto& s : ui.spans)
      if (s.x < 1028 && s.text == w.substr(0, s.text.size()) && s.text.size() >= std::min<size_t>(w.size(), 20)) {
        hit = &s;
        break;
      }
    if (!hit) fprintf(stderr, "missing or changed: [%s]\n", w.c_str());
    assert(hit);
    if (IsArtLine(w)) {
      // Whole line, every space kept, first column at the same x as the others.
      if (hit->text != w) fprintf(stderr, "art changed: [%s] -> [%s]\n", w.c_str(), hit->text.c_str());
      assert(hit->text == w);
      if (art_x < 0) art_x = hit->x;
      assert(hit->x == art_x);
      ++art;
    }
  }
  assert(art == 8);  // 5 banner rows + 3 rules
  for (auto& s : ui.spans)
    if (s.y > kPageTop + 60 && s.y < kActivityTop - 30) {
      if (s.r > 1028) fprintf(stderr, "past the card: [%s] r=%d\n", s.text.c_str(), s.r);
      assert(s.r <= 1028);
    }
  cairo_surface_write_to_png(cairo_get_target(ctx), png.c_str());
  ui.console_open_ = false;
}

int main(int argc, char** argv) {
  const std::string out = argc > 1 ? argv[1] : ".";
  Surface buffer(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buffer.get());
  const std::vector<std::string> log = Lines("tests/custom/fakeroot/installer.log");

  // Cutting and wrapping rules.
  std::vector<std::string> r;
  BreakLine("  ___      _____     ____   ____    ___ ", 20, 18, r);
  assert(r.size() == 1 && r[0] == std::string("  ___      _____     ").substr(0, 17) + "...");
  r.clear();
  BreakLine("Source: samsung/m3qxxx/qssi_64:17/CP2A user/release-keys and more", 30, 28, r);
  assert(r.size() > 1 && r[0].size() <= 30);
  assert(IsArtLine("****************************************") && IsArtLine(" \\__, | _  ___) | _  / __/  / __/  \\__, |"));
  assert(!IsArtLine("K4_UN1CA 9.3.229 for Galaxy A52s 5G"));

  // Default font, then the widest and narrowest theme UI fonts: installer output
  // keeps the built-in fixed font in all of them.
  for (int cw : {20, 27, 16}) {
    ScreenRecoveryUI ui;
    ui.home.dashboard = false;
    ui.char_width_ = cw;
    ui.char_height_ = cw * 2;
    Check(ui, log, out + "/console-banner-cw" + std::to_string(cw) + ".png");
  }
  // The Activity detail names the last real step, never a piece of the art.
  for (auto& l : log)
    if (!IsArtLine(l)) assert(l.find("/_/") == std::string::npos);
  return 0;
}
