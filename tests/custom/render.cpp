// Exercise the native draw path on the host. Cairo replaces minui for this test.
#include "mock_ui.h"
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
