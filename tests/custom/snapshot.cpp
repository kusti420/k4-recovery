// A writer can advance after a frame samples progress but before the panel
// is painted. The rail, console cache key and panel must agree on that frame.
#include "theme_host.h"

static std::string source;
static int samples;
static void Publish(int percent) {
  std::ofstream out(source);
  out << wall_now() << ' ' << percent << ' ' << percent << " 100 Running update.zip\n";
  out.close();
  assert(out);
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  char dir[] = "/tmp/k4-snapshot.XXXXXX";
  if (!mkdtemp(dir)) return 2;
  source = std::string(dir) + "/harness.progress";
  Surface target(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(target.get());
  int failures = 0;
  for (int i = 1; i < argc; ++i) {
    std::string id = argv[i];
    ScreenRecoveryUI ui;
    ui.tmp_dir_ = dir;
    ui.sideload_path_ = std::string(dir) + "/sideload.progress";
    if (!LoadThemeHost(ui, "themes/" + id, id)) return 2;
    for (bool console : {false, true}) {
      ui.console_open_ = console;
      ui.home.dashboard = !console;
      Publish(10);
      samples = 0;
      android::base::on_usb_read = [] { if (++samples == 1) Publish(90); };
      auto draw = [&] {
        if (!console) return ui.DrawDashboard();
        ui.ConsoleBackgroundKey();
        ui.DrawSampledActivity();
      };
      draw();
      int first = ui.activity_.percent;
      draw();
      bool pass = first == 10 && ui.activity_.percent == 90 && samples == 2;
      failures += !pass;
      printf("%s %s %s frames=%d,%d samples=%d\n", pass ? "PASS" : "FAIL",
             id.c_str(), console ? "console" : "home", first, ui.activity_.percent, samples);
    }
  }
  cairo_destroy(ctx);
  unlink(source.c_str());
  rmdir(dir);
  return failures != 0;
}
