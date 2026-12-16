// Exercise the native draw path on the host. Cairo replaces minui for this test.
#include <cairo/cairo.h>
#include <cassert>
#include <fcntl.h>
#include <unistd.h>
#include <memory>
#include <algorithm>
#include "../../recovery_ui/custom_home.h"
namespace android::base {
std::string GetProperty(const char*, const char*) { return "adb"; }
}
using Surface = std::shared_ptr<cairo_surface_t>;
Surface load(const char* name) {
  Surface s(cairo_image_surface_create_from_png(name), cairo_surface_destroy);
  assert(!cairo_surface_status(s.get()));
  return s;
}
cairo_t* ctx;
int frame;
double now() { return (frame + 0.1) / 24; }
void gr_color(int r, int g, int b, int a) {
  cairo_set_source_rgba(ctx,r/255.,g/255.,b/255.,a/255.);
}
void gr_fill(int x,int y,int r,int b) {
  assert(x>=0 && y>=0 && r<=1080 && b<=2400);
  cairo_rectangle(ctx,x,y,r-x,b-y);
  cairo_fill(ctx);
}
struct Menu {
  bool IsDashboard(){return true;}
  void SetMenuHeight(int h){assert(h>0);}
  int selection(){return 0;}
};
struct ScreenRecoveryUI {
  bool show_text = true, fastbootd_logo_enabled_=false,charging_=false;
  Menu home;
  Menu* menu_=&home;
  int ScreenWidth() const{return 1080;}
  int ScreenHeight() const{return 2400;}
  int MenuItemHeight(){return 100;}
  int MenuItemSpacing(){return 20;}
  int batt_capacity_=86, char_width_=20;
  enum {EMPTY,DETERMINATE,ERROR,ERASING};
  int progressBarType=EMPTY,current_icon_=EMPTY;
  float progressScopeStart=0,progress=.5,progressScopeSize=1;
  Surface tiles_=load("res-xxhdpi/images/custom_tiles.png");
  Surface title_=load("res-xxhdpi/images/custom_title.png");
  Surface fish_=load("res-xxhdpi/images/custom_fish.png");
  void DrawTextLine(int x,int y,std::string text,bool bold){
    cairo_select_font_face(ctx,"monospace",CAIRO_FONT_SLANT_NORMAL,bold?CAIRO_FONT_WEIGHT_BOLD:CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(ctx,32);
    cairo_move_to(ctx,x,y+31);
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
  void DrawDashboard();
  void DrawActivity();
};
#include "../../recovery_ui/dashboard.inc"
int main(int argc,char** argv){
  Surface buffer(cairo_image_surface_create(CAIRO_FORMAT_RGB24,1080,2400),cairo_surface_destroy);
  ctx=cairo_create(buffer.get());
  ScreenRecoveryUI ui;
  assert(ui.HasDashboard());
  for(frame=0;frame<29;++frame){
    ui.DrawDashboard();
    cairo_surface_flush(buffer.get());
    auto data=cairo_image_surface_get_data(buffer.get());
    for(int y=32;y<88;y++)for(int x=512;x<568;x++){
      const auto px=data+y*cairo_image_surface_get_stride(buffer.get())+x*4;
      assert(!px[0]&&!px[1]&&!px[2]);
    }
    if(!frame && argc>1) assert(!cairo_surface_write_to_png(buffer.get(),argv[1]));
  }
  ui.progressBarType=ScreenRecoveryUI::DETERMINATE;
  ui.DrawActivity();
  ui.menu_=nullptr;
  assert(!ui.HasDashboard());
  cairo_destroy(ctx);
}
