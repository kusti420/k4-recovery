#pragma once
// Host stand-in for ScreenRecoveryUI and minui. Cairo replaces minui.
#include <cairo/cairo.h>
#include <cmath>
#include <cassert>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <memory>
#include <map>
#include <string>
#include <vector>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include "../../recovery_ui/custom_home.h"
#include "../../recovery_ui/theme.h"
#include "../../recovery_ui/include/recovery_ui/sideload_status.h"
#include "../../recovery_ui/include/recovery_ui/size_text.h"
#include "../../recovery_ui/include/recovery_ui/credential_pad.h"
#include "../../recovery_ui/include/recovery_ui/theme_picker.h"
#include "../../recovery_ui/include/recovery_ui/log_layout.h"
#include "../../recovery_ui/include/recovery_ui/operation.h"
namespace android::base {
inline std::string Trim(const std::string& s) {
  const size_t first = s.find_first_not_of(" \t\n\v\f\r");
  return first == s.npos ? "" : s.substr(first, s.find_last_not_of(" \t\n\v\f\r") - first + 1);
}
std::map<std::string, std::string> props{{"sys.usb.state", "adb"}};
void (*on_usb_read)() = nullptr;
std::string GetProperty(const char* k, const char* d) {
  if (on_usb_read && !strcmp(k, "sys.usb.state")) on_usb_read();
  auto it = props.find(k);
  return it == props.end() ? d : it->second;
}
}
using Surface = std::shared_ptr<cairo_surface_t>;
Surface load(const char* name) {
  Surface s(cairo_image_surface_create_from_png(name), cairo_surface_destroy);
  assert(!cairo_surface_status(s.get()));
  return s;
}
cairo_t* ctx;
// Cost counters for the bench: calls, pixels written, pixels alpha-blended.
long fills, fill_px, blend_px, blit_px;
double cur_alpha = 1;
// Art check: spans are still recorded but no glyph is painted, so the
// pixels beneath every text box can be read back.
bool no_text = false;
int cur_rgb[3];
int frame;
void (*on_clock_draw)() = nullptr;
double now() { return (frame + 0.1) / 24; }
// Wall clock from the frame counter too (2026-01-01 00:00:10 at frame 0):
// a slow, loaded host must not move a minute or a progress-file age.
time_t wall_now() { return 1767225610 + static_cast<time_t>(now()); }
void gr_color(int r, int g, int b, int a) {
  cur_alpha = a / 255.;
  cur_rgb[0] = r, cur_rgb[1] = g, cur_rgb[2] = b;
  cairo_set_source_rgba(ctx,r/255.,g/255.,b/255.,a/255.);
}
void gr_fill(int x,int y,int r,int b) {
  assert(x>=0 && y>=0 && r<=1080 && b<=2400);
  if (r > x && b > y) { ++fills; long a = long(r - x) * (b - y); fill_px += a; if (cur_alpha < 1) blend_px += a; }
  cairo_rectangle(ctx,x,y,r-x,b-y);
  cairo_fill(ctx);
}
enum class UIElement { MENU, MENU_SEL_BG, MENU_SEL_BG_ACTIVE };
int gr_fb_width(){return 1080;}
int gr_fb_height(){return 2400;}
int gr_get_width(cairo_surface_t* s){return cairo_image_surface_get_width(s);}
int gr_get_height(cairo_surface_t* s){return cairo_image_surface_get_height(s);}
struct Menu {
  bool dashboard=true;
  bool IsDashboard(){return dashboard;}
  void SetMenuHeight(int h){assert(h>0);}
  int sel = 0;
  int selection(){return sel;}
  std::string TextItem(int i){static const char* n[]={"Install","Wipe","Backup","Restore","Mount","Files","Advanced","Reboot","Activity logs"};return i>=0&&i<9?n[i]:"";}
};
// One drawn console row: a wrapped piece of a log line and how it is shown.
struct ConsoleRow {
  enum : uint8_t { kPlain, kNoise, kWarn, kError, kStep };
  std::string text;
  uint8_t kind = kPlain;
  bool first = true;  // first row of its log line; later rows are indented
  int repeat = 1;     // identical consecutive lines collapsed into this one
  int64_t source = -1;  // absolute start byte of the LOG line, shared by wrapped rows
};
struct ScreenRecoveryUI {
  bool show_text = true, fastbootd_logo_enabled_=false,charging_=false;
  Menu home;
  Menu* menu_=&home;
  int ScreenWidth() const{return 1080;}
  int ScreenHeight() const{return 2400;}
  int MenuItemHeight(){return 100;}
  int MenuItemSpacing(){return 20;}
  int batt_capacity_=86, char_width_=20, char_height_=40;
  enum {EMPTY,DETERMINATE,INDETERMINATE,ERROR,ERASING,NONE};
  int progressBarType=EMPTY,current_icon_=EMPTY;
  std::string last_step_, first_error_;
  operation::Machine op_;
  std::string sideload_path_ = "tests/custom/fakeroot/tmp/sideload.progress";  // private: the host /tmp is shared
  float progressScopeStart=0,progress=.5,progressScopeSize=1;
  Surface tiles_=load("res-xxhdpi/images/custom_tiles.png");
  Surface title_=load("res-xxhdpi/images/custom_title.png");
  Surface fish_=load("res-xxhdpi/images/custom_fish.png");
  Surface back_icon_=load("res-xxhdpi/images/ic_back.png");
  Surface back_icon_sel_=load("res-xxhdpi/images/ic_back_sel.png");
  // Text spans drawn this frame, for the fit test: left, top, right (fixed advance).
  struct Span { int x, y, r; std::string text; int h = 0; bool bold = false, cut = false; int rgb[3] = {0, 0, 0}; };
  // Icons blitted this frame (full screen backgrounds excluded), for the safe-area test.
  std::vector<theme::Rect> icons;
  std::vector<Span> spans;
  int menu_char_width_=27, menu_char_height_=48;
  void MenuText(int x,int y,const std::string& text,bool bold) const {
    spans_note(x, y, x + static_cast<int>(text.size()) * menu_char_width_, text, menu_char_height_, bold);
    if (no_text) return;
    cairo_select_font_face(ctx,"monospace",CAIRO_FONT_SLANT_NORMAL,bold?CAIRO_FONT_WEIGHT_BOLD:CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(ctx,44);
    cairo_move_to(ctx,x,y+40);
    cairo_show_text(ctx,text.c_str());
  }
  // A run of glyphs drawn one by one (proportional big/mid type) is one span.
  bool in_run_ = false;
  void TextRun(bool begin, int x, int y, int r, int h, const std::string& s) const {
    auto* self = const_cast<ScreenRecoveryUI*>(this);
    self->in_run_ = begin;
    if (!begin) spans_note(x, y, r, s, h, false);
  }
  void spans_note(int x,int y,int r,const std::string& t,int h,bool bold=false) const {
    if (in_run_) return;
    const_cast<ScreenRecoveryUI*>(this)->spans.push_back({x,y,r,t,h,bold,r>1080||y+h>2400,{cur_rgb[0],cur_rgb[1],cur_rgb[2]}});
  }
  void DrawMenuRow(int x, int y, int w, int h, const std::string& item, bool selected) const;
  bool DrawItemText(int x, int y, int w, int h, const std::string& item, bool selected) const;
  mutable bool rows_scroll_ = false;
  void DrawTextLine(int x,int y,std::string text,bool bold) const {
    if (on_clock_draw && x == theme::kStatusClock.x && y == theme::kStatusClock.y) on_clock_draw();
    spans_note(x, y, x + static_cast<int>(text.size()) * char_width_, text, char_height_, bold);
    if (no_text) return;
    cairo_select_font_face(ctx,"monospace",CAIRO_FONT_SLANT_NORMAL,bold?CAIRO_FONT_WEIGHT_BOLD:CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(ctx,32);
    cairo_move_to(ctx,x,y+31);
    cairo_show_text(ctx,text.c_str());
  }
  // Built-in fixed font (fonts/18x32 on xxhdpi): installer and log output.
  int mono_w_=18, mono_h_=32;
  void DrawMonoLine(int x,int y,const std::string& text,bool bold) const {
    spans_note(x, y, x + static_cast<int>(text.size()) * mono_w_, text, mono_h_);
    if (no_text) return;
    cairo_select_font_face(ctx,"monospace",CAIRO_FONT_SLANT_NORMAL,bold?CAIRO_FONT_WEIGHT_BOLD:CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(ctx,30);
    cairo_move_to(ctx,x,y+26);
    cairo_show_text(ctx,text.c_str());
  }
  // Theme font: a minui atlas (96 glyphs, normal row then bold row), drawn
  // as an alpha mask the way gr_text does; set pixels count as blended.
  void TText(int x,int y,const std::string& text,bool bold) const {
    if (!theme_font_) { const_cast<ScreenRecoveryUI*>(this)->DrawTextLine(x,y,text,bold); return; }
    const int cw=theme_font_w_, ch=theme_font_h_;
    spans_note(x, y, x + static_cast<int>(text.size()) * cw, text, ch, bold);
    if (no_text) return;
    unsigned char* d=cairo_image_surface_get_data(theme_font_.get());
    const int stride=cairo_image_surface_get_stride(theme_font_.get());
    const bool has_bold = cairo_image_surface_get_height(theme_font_.get()) >= 2*ch;
    for (char c: text) {
      if (x+cw>1080 || y+ch>2400) break;
      if (c>=' ' && c<127) {
        const int gx=(c-' ')*cw, gy=bold&&has_bold?ch:0;
        for (int yy=0;yy<ch;++yy) for (int xx=0;xx<cw;++xx) if (d[(gy+yy)*stride+gx+xx]) ++blend_px;
        cairo_save(ctx);
        cairo_rectangle(ctx,x,y,cw,ch); cairo_clip(ctx);
        cairo_mask_surface(ctx,theme_font_.get(),x-gx,y-gy);
        cairo_restore(ctx);
      }
      x+=cw;
    }
  }
  void DrawSurface(cairo_surface_t* surface,int sx,int sy,int w,int h,int x,int y) const {
    blit_px += long(w) * h;
    if (w < 1080 || h < 2400) const_cast<ScreenRecoveryUI*>(this)->icons.push_back({x, y, w, h});
    assert(sx+w<=cairo_image_surface_get_width(surface) && sy+h<=cairo_image_surface_get_height(surface));
    assert(x>=0 && y>=0 && x+w<=1080 && y+h<=2400);
    cairo_set_source_surface(ctx,surface,x-sx,y-sy);
    cairo_rectangle(ctx,x,y,w,h);
    cairo_fill(ctx);
  }
  bool HasDashboard() const;
  bool Styled() const;
  void DrawStatusBar();
  void DrawPageHeader(bool back, bool back_selected);
  void DrawCard(int x, int y, int w, int h, int kind) const;
  void DrawDashboard();
  void DrawActivity();
  void DrawSampledActivity();
  void DrawBackdrop() const;
  void DrawInstallHero();
  struct Startup { int step = 3; std::string label, detail; bool fresh = false; };
  Startup StartupState() const;
  mutable Startup startup_cache_;
  mutable double startup_next_ = 0;
  void DrawConsole();
  void DrawConsoleCard() const;
  std::string ConsoleBackgroundKey();
  struct Activity {
    std::string label, detail;
    int percent = 0, state = 0;  // state: 0 idle, 1 working, 2 done, 3 error
    bool show_percent = false, pulse = false, usb = false;
  };
  Activity ComputeActivity();
  bool ActivityChanged(const Activity& a) const;
  void DrawActivityLive();
  void DrawHeroRing(bool live = false);
  void DrawFish();
  template <typename Render> void DrawOwedFrame(Render render);
  void RefreshConsoleLive();
  bool DrawAnimationFrame(bool install_page);
  bool FishOn() const;
  bool anim_drew_ = false;  // the last animation frame changed pixels
  Activity activity_;
  custom::PanelArbiter arbiter_;  // who owns the Activity panel
  double anim_poll_at_ = 0;
  long drawn_minute_ = 0;
  long console_size_ = -1;
  int full_pending_ = 2;  // full redraws still owed to the other buffer
  // ---- Themes (theme.h, theme_draw.inc).
  theme::Theme theme_;
  theme::Geometry geo_ = theme::HomeGeometry(theme::Theme{});
  theme::Rect act_rect_, live_bar_;
  theme::Activity act_style_ = theme::Activity::Card;
  bool act_home_ = false;
  struct Ring { int cx = 0, cy = 0, r = 0; } ring_;
  int hero_cx_ = 540, hero_cy_ = 1080, hero_r_ = 300;
  int theme_font_w_ = 0, theme_font_h_ = 0, console_cols_ = 0;
  double last_motion_t_ = 0;
  std::vector<std::string> steps_;
  int TCW() const;
  int TCH() const;
  void TCenter(int cx, int y, const std::string& s, bool bold) const;
  void Patch(int l, int t, int r, int b, theme::Rgb fill) const;
  void DrawBackdropThemed(bool home) const;
  void DrawCardThemed(int x, int y, int w, int h, int kind) const;
  void DrawBackArrow(bool selected) const;
  void DrawPageHeaderThemed(bool back, bool back_selected);
  void DrawRowThemed(int x, int y, int w, int h, int kind) const;
  theme::Rgb RowGround(int kind) const;
  void DrawRowTextThemed(int x, int y, int w, int h, const std::string& item, bool selected) const;
  int DrawPageHeadings(int x, int y, const std::vector<std::string>& headers) const;
  static std::string PageNameOf(const std::vector<std::string>& headers);
  void DrawLogPanel(int x, int y, int w, int h) const;
  int LogPitch() const;
  void DrawLogRow(int x, int y, const std::string& row) const;
  std::string page_name_;
  std::vector<std::string> page_items_;
  void DrawSelection(const theme::Rect& r) const;
  void DrawHomeItem(int i, const theme::Rect& r, bool selected);
  void DrawConsoleButtonThemed(const theme::Rect& r) const;
  void DrawDashboardThemed();
  theme::Rgb ActBody() const;
  void DrawActivityThemed();
  void DrawRingLive();
  bool DrawDigits(int cx, int cy, const std::string& s) const;
  void DrawActivityLiveThemed();
  void DrawInstallThemed();
  void ReadConsole(int cols, int line_h);
  Surface home_img_, home_sel_img_, page_img_, title_img_, theme_font_;
  Surface big_font_;
  // Background animation layer (theme_draw.inc DrawRain): an A8 atlas.
  Surface rain_font_;
  int rain_w_ = 0, rain_h_ = 0;
  int rain_seen_tick_ = -1, rain_owed_ = 0;
  mutable int rain_drawn_tick_ = -1;
  double rain_pause_until_ = 0;
  bool RainOn() const;
  int RainTick() const;
  void DrawRain();
  bool RainFrame(const unsigned char** px, int* stride) const {
    cairo_surface_t* s = cairo_get_target(ctx);
    if (cairo_surface_get_type(s) != CAIRO_SURFACE_TYPE_IMAGE || cairo_image_surface_get_width(s) != 1080) return false;
    cairo_surface_flush(s);
    *px = cairo_image_surface_get_data(s);
    *stride = cairo_image_surface_get_stride(s);
    return true;
  }
  void RainGlyph(int x, int y, int glyph) const {
    const int gx = (1 + glyph % 94) * rain_w_;
    unsigned char* d = cairo_image_surface_get_data(rain_font_.get());
    const int stride = cairo_image_surface_get_stride(rain_font_.get());
    for (int yy = 0; yy < rain_h_; ++yy) for (int xx = 0; xx < rain_w_; ++xx) if (d[yy * stride + gx + xx]) ++blend_px;
    cairo_save(ctx);
    cairo_rectangle(ctx, x, y, rain_w_, rain_h_); cairo_clip(ctx);
    cairo_mask_surface(ctx, rain_font_.get(), x - gx, y);
    cairo_restore(ctx);
    cairo_surface_mark_dirty(cairo_get_target(ctx));
  }
  // The phone reads text from the pixels; the host's art check draws frames
  // without glyphs (no_text), so the recorded spans stand in for them.
  bool rain_spans_ = true;  // false: avoid text by its pixels only, as the phone does
  void RainBlockText(std::vector<theme::Rect>* out) const {
    if (!rain_spans_) return;
    for (const auto& s : spans) out->push_back({ s.x, s.y, s.r - s.x, s.h });
  }
  int big_font_w_ = 0, big_font_h_ = 0;
  std::vector<int> big_left_, big_adv_;
  int BigW(const std::string& s, int cell) const;
  int BigH(int cell) const;
  void BigT(int x, int y, const std::string& s, int cell, bool dots) const;
  Surface mid_font_;
  int mid_font_w_ = 0, mid_font_h_ = 0;
  std::vector<int> mid_left_, mid_adv_;
  int MidW(const std::string& s) const;
  void MidT(int x, int y, const std::string& s) const;
  // Proportional body text (theme key body_font + its .metrics).
  int body_font_w_ = 0, body_font_h_ = 0;
  std::vector<int> body_left_[2], body_adv_[2];
  int BW(const std::string& s, bool bold = false) const;
  void BText(int x, int y, const std::string& s, bool bold) const;
  std::string BFit(const std::string& s, int px, int cw_unused = 0) const;
  Surface body_font_;
  Surface name_font_;
  int name_font_w_ = 0, name_font_h_ = 0;
  std::vector<int> name_left_, name_adv_;
  int NameW(const std::string& s) const;
  void NameT(int x, int y, const std::string& s) const;
  bool console_open_ = false, install_console_ = false;
  double console_px_ = 0;
  std::string console_title_ = "CONSOLE";
  int console_scroll_ = 0, console_rows_ = 1;
  double console_read_at_ = 0;
  std::vector<ConsoleRow> console_lines_;
  std::vector<std::string> installer_out_;
  unsigned long installer_gen_ = 0, console_gen_ = 0;
  int console_line_h_ = 36;
  int console_pill_x_ = 0, console_pill_y_ = 0, console_pill_w_ = 0, console_pill_h_ = 0;
  std::string console_log_ = "tests/custom/fakeroot/tmp/recovery.log";  // private (absent): the host /tmp is shared
  std::string sys_root_ = "tests/custom/fakeroot/ready";
  // Directory of the harness and adb push progress files (host tests: a private one).
  std::string tmp_dir_ = "tests/custom/fakeroot/tmp";
  void DrawCredential();
  bool cred_open_ = false;
  credential::Pad cred_pad_;
  std::string cred_title_, cred_msg_, cred_err_;
  int cred_attempts_ = 0;
  // Theme picker (picker.inc).
  using GRSurfaceT = cairo_surface_t;
  theme_picker::State* picker_ = nullptr;
  Menu* picker_home_ = &home;
  bool picker_preview_ = false;
  std::map<std::string, Surface> thumbs_;
  std::string thumb_dir_ = "themes";
  GRSurfaceT* PickerThumb(const std::string& id) {
    auto it = thumbs_.find(id);
    if (it == thumbs_.end()) {
      const std::string f = id == "default" ? "res-xxhdpi/images/theme_thumb_default.png" : thumb_dir_ + "/" + id + "/thumb.png";
      Surface s(cairo_image_surface_create_from_png(f.c_str()), cairo_surface_destroy);
      if (cairo_surface_status(s.get()) || cairo_image_surface_get_width(s.get()) != theme_picker::kThumbW ||
          cairo_image_surface_get_height(s.get()) != theme_picker::kThumbH) s = nullptr;
      it = thumbs_.emplace(id, s).first;
    }
    return it->second.get();
  }
  std::vector<int> text_left_, text_adv_;
  int PropW(const std::string& s) const;
  void PropT(int x, int y, const std::string& s, bool bold) const;
  std::string PropFit(const std::string& s, int px) const;
  void DrawThemePicker();
  void DrawPickerThumb(const theme_picker::State& s, size_t i);
  void DrawPickerBar();
  theme::Rect t_home_activity() const;
};
#include "../../recovery_ui/dashboard.inc"
#include "../../recovery_ui/credential.inc"
#include "../../recovery_ui/include/recovery_ui/ui_strings.h"
#include "../../recovery_ui/picker.inc"
custom_settings::Settings& custom_settings::Current() { static Settings s; return s; }
