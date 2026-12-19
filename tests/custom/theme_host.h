#pragma once
// Load a theme on the host the way ScreenRecoveryUI::LoadTheme does on the phone.
#include <fstream>
#include <sstream>
#include "mock_ui.h"

inline Surface LoadPng(const std::string& path) {
  Surface s(cairo_image_surface_create_from_png(path.c_str()), cairo_surface_destroy);
  if (cairo_surface_status(s.get())) return nullptr;
  return s;
}

// The host twin of ScreenRecoveryUI::LoadTheme.
inline bool LoadThemeHost(ScreenRecoveryUI& ui, const std::string& dir, const std::string& id) {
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

