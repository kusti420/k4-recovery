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
namespace android::base {
std::map<std::string, std::string> props{{"sys.usb.state", "adb"}};
std::string GetProperty(const char* k, const char* d) { auto it = props.find(k); return it == props.end() ? d : it->second; }
}
using Surface = std::shared_ptr<cairo_surface_t>;
Surface load(const char* name) {
  Surface s(cairo_image_surface_create_from_png(name), cairo_surface_destroy);
  assert(!cairo_surface_status(s.get()));
  return s;
}
cairo_t* ctx;
// Cost counters for the bench: calls, pixels written, pixels alpha-blended.
long fills, fill_px, blend_px;
double cur_alpha = 1;
int frame;
double now() { return (frame + 0.1) / 24; }
void gr_color(int r, int g, int b, int a) {
  cur_alpha = a / 255.;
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
  int selection(){return 0;}
};
// One drawn console row: a wrapped piece of a log line and how it is shown.
struct ConsoleRow {
  enum : uint8_t { kPlain, kNoise, kWarn, kError, kStep };
  std::string text;
  uint8_t kind = kPlain;
  bool first = true;  // first row of its log line; later rows are indented
  int repeat = 1;     // identical consecutive lines collapsed into this one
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
  enum {EMPTY,DETERMINATE,INDETERMINATE,ERROR,ERASING};
  int progressBarType=EMPTY,current_icon_=EMPTY;
  std::string last_step_;
  float progressScopeStart=0,progress=.5,progressScopeSize=1;
  Surface tiles_=load("res-xxhdpi/images/custom_tiles.png");
  Surface title_=load("res-xxhdpi/images/custom_title.png");
  Surface fish_=load("res-xxhdpi/images/custom_fish.png");
  Surface back_icon_=load("res-xxhdpi/images/ic_back.png");
  Surface back_icon_sel_=load("res-xxhdpi/images/ic_back_sel.png");
  // Text spans drawn this frame, for the fit test: left, top, right (fixed advance).
  struct Span { int x, y, r; std::string text; };
  std::vector<Span> spans;
  int menu_char_width_=27, menu_char_height_=48;
  void MenuText(int x,int y,const std::string& text,bool bold) const {
    spans_note(x, y, x + static_cast<int>(text.size()) * menu_char_width_, text);
    cairo_select_font_face(ctx,"monospace",CAIRO_FONT_SLANT_NORMAL,bold?CAIRO_FONT_WEIGHT_BOLD:CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(ctx,44);
    cairo_move_to(ctx,x,y+40);
    cairo_show_text(ctx,text.c_str());
  }
  void spans_note(int x,int y,int r,const std::string& t) const {
    const_cast<ScreenRecoveryUI*>(this)->spans.push_back({x,y,r,t});
  }
  void DrawMenuRow(int x, int y, int w, int h, const std::string& item, bool selected) const;
  bool DrawItemText(int x, int y, int w, int h, const std::string& item, bool selected) const;
  void DrawTextLine(int x,int y,std::string text,bool bold) const {
    spans_note(x, y, x + static_cast<int>(text.size()) * char_width_, text);
    cairo_select_font_face(ctx,"monospace",CAIRO_FONT_SLANT_NORMAL,bold?CAIRO_FONT_WEIGHT_BOLD:CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(ctx,32);
    cairo_move_to(ctx,x,y+31);
    cairo_show_text(ctx,text.c_str());
  }
  // Built-in fixed font (fonts/18x32 on xxhdpi): installer and log output.
  int mono_w_=18, mono_h_=32;
  void DrawMonoLine(int x,int y,const std::string& text,bool bold) const {
    spans_note(x, y, x + static_cast<int>(text.size()) * mono_w_, text);
    cairo_select_font_face(ctx,"monospace",CAIRO_FONT_SLANT_NORMAL,bold?CAIRO_FONT_WEIGHT_BOLD:CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(ctx,30);
    cairo_move_to(ctx,x,y+26);
    cairo_show_text(ctx,text.c_str());
  }
  void DrawSurface(cairo_surface_t* surface,int sx,int sy,int w,int h,int x,int y){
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
  void DrawActivityLive();
  void DrawHeroRing();
  void DrawFish();
  bool DrawAnimationFrame(bool install_page);
  Activity activity_;
  double anim_poll_at_ = 0;
  long drawn_minute_ = 0;
  long console_size_ = -1;
  int full_pending_ = 2;  // full redraws still owed to the other buffer
  bool console_open_ = false;
  double console_px_ = 0;
  std::string console_title_ = "CONSOLE";
  int console_scroll_ = 0, console_rows_ = 1;
  double console_read_at_ = 0;
  std::vector<ConsoleRow> console_lines_;
  int console_line_h_ = 36;
  int console_pill_x_ = 0, console_pill_y_ = 0, console_pill_w_ = 0, console_pill_h_ = 0;
  std::string console_log_ = "/tmp/recovery.log";
  std::string sys_root_ = "tests/custom/fakeroot/ready";
};
#include "../../recovery_ui/dashboard.inc"
custom_settings::Settings& custom_settings::Current() { static Settings s; return s; }
