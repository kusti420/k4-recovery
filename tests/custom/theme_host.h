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
  ui.home_img_ = ui.home_sel_img_ = ui.page_img_ = ui.title_img_ = ui.theme_font_ = ui.big_font_ = ui.mid_font_ = ui.name_font_ = ui.body_font_ = nullptr;
  ui.big_font_w_ = ui.big_font_h_ = ui.mid_font_w_ = ui.mid_font_h_ = ui.name_font_w_ = ui.name_font_h_ = ui.body_font_w_ = ui.body_font_h_ = 0;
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
  auto atlas = [&](const std::string& file, Surface* out, int* cw, int* ch) {
    Surface png = LoadPng(file.rfind("res-", 0) == 0 ? file : dir + "/" + file);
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
    *out = a8;
    *cw = w / 96;
    *ch = h / 2;
    return true;
  };
  if (!t.font.empty() && !atlas(t.font, &ui.theme_font_, &ui.theme_font_w_, &ui.theme_font_h_)) return false;
  ui.text_left_.clear(), ui.text_adv_.clear();
  if (ui.theme_font_)  // body text spacing (text_spacing = ink), as LoadTheme
    theme::InkSpans(cairo_image_surface_get_data(ui.theme_font_.get()), cairo_image_surface_get_stride(ui.theme_font_.get()),
                    ui.theme_font_w_, ui.theme_font_h_, &ui.text_left_, &ui.text_adv_, std::max(3, ui.theme_font_h_ / 12));
  ui.rain_font_ = nullptr, ui.rain_w_ = ui.rain_h_ = 0;
  ui.rain_seen_tick_ = ui.rain_drawn_tick_ = -1, ui.rain_owed_ = 0, ui.rain_pause_until_ = 0;
  if (!t.rain_font.empty() && (!atlas(t.rain_font, &ui.rain_font_, &ui.rain_w_, &ui.rain_h_) || ui.rain_w_ > 60 || ui.rain_h_ > 80)) {
    fprintf(stderr, "%s: bad rain font\n", id.c_str());
    return false;
  }
  if (!t.big_font.empty() &&
      (!atlas(t.big_font, &ui.big_font_, &ui.big_font_w_, &ui.big_font_h_) || ui.big_font_w_ * 8 > 1000)) {
    fprintf(stderr, "%s: bad big font\n", id.c_str());
    return false;
  }
  if (ui.big_font_)
    theme::InkSpans(cairo_image_surface_get_data(ui.big_font_.get()), cairo_image_surface_get_stride(ui.big_font_.get()),
                    ui.big_font_w_, ui.big_font_h_, &ui.big_left_, &ui.big_adv_);
  if (!t.mid_font.empty() && !atlas(t.mid_font, &ui.mid_font_, &ui.mid_font_w_, &ui.mid_font_h_)) {
    fprintf(stderr, "%s: bad mid font\n", id.c_str());
    return false;
  }
  if (ui.mid_font_)
    theme::InkSpans(cairo_image_surface_get_data(ui.mid_font_.get()), cairo_image_surface_get_stride(ui.mid_font_.get()),
                    ui.mid_font_w_, ui.mid_font_h_, &ui.mid_left_, &ui.mid_adv_);
  if (!t.body_font.empty()) {
    // As LoadTheme: atlas + .metrics, same height as the theme font.
    std::ifstream mf(dir + "/" + t.body_font.substr(0, t.body_font.rfind('.')) + ".metrics");
    std::stringstream ms;
    ms << mf.rdbuf();
    if (!atlas(t.body_font, &ui.body_font_, &ui.body_font_w_, &ui.body_font_h_) || !mf ||
        (ui.theme_font_ && ui.body_font_h_ != ui.theme_font_h_) ||
        !theme::ParseMetrics(ms.str(), ui.body_font_w_, ui.body_left_, ui.body_adv_)) {
      fprintf(stderr, "%s: bad body font\n", id.c_str());
      return false;
    }
  }
  if (!t.name_font.empty() && !atlas(t.name_font, &ui.name_font_, &ui.name_font_w_, &ui.name_font_h_)) {
    fprintf(stderr, "%s: bad name font\n", id.c_str());
    return false;
  }
  if (ui.name_font_)
    theme::InkSpans(cairo_image_surface_get_data(ui.name_font_.get()), cairo_image_surface_get_stride(ui.name_font_.get()),
                    ui.name_font_w_, ui.name_font_h_, &ui.name_left_, &ui.name_adv_);
  if (id == "default" && atlas("res-xxhdpi/images/custom_display.png", &ui.mid_font_, &ui.mid_font_w_, &ui.mid_font_h_))
    // As LoadTheme: the default theme's display type for sub page headlines.
    theme::InkSpans(cairo_image_surface_get_data(ui.mid_font_.get()), cairo_image_surface_get_stride(ui.mid_font_.get()),
                    ui.mid_font_w_, ui.mid_font_h_, &ui.mid_left_, &ui.mid_adv_);
  if (id == "default" && atlas("res-xxhdpi/images/custom_body.png", &ui.body_font_, &ui.body_font_w_, &ui.body_font_h_))
    // As LoadTheme: the default's body type, advances from the glyph ink.
    for (int r = 0; r < 2; ++r)
      theme::InkSpans(cairo_image_surface_get_data(ui.body_font_.get()) + r * ui.body_font_h_ * cairo_image_surface_get_stride(ui.body_font_.get()),
                      cairo_image_surface_get_stride(ui.body_font_.get()), ui.body_font_w_, ui.body_font_h_, &ui.body_left_[r], &ui.body_adv_[r],
                      std::max(3, ui.body_font_h_ / 12));
  ui.theme_ = t;
  ui.geo_ = theme::HomeGeometry(t);
  ui.steps_.clear();
  return true;
}


// Hold the rain at one step (as the install pause does on the phone): live
// frames then run over rain, so tests of live frames see them.
inline void FreezeRain(ScreenRecoveryUI& ui, int tick = 100) {
  ui.rain_pause_until_ = 1e18;
  ui.rain_drawn_tick_ = ui.rain_seen_tick_ = tick;
  ui.rain_owed_ = 0;
}
