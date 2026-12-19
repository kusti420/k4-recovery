// Draw cost per frame on the host: wall time with cairo, gr_fill calls, pixels
// written and pixels alpha-blended (the expensive part for software minui).
#include "cpu_clock.h"
#include <chrono>
#include <cstdio>
#include "mock_ui.h"

template <typename F>
void bench(const char* name, F draw) {
  fills = fill_px = blend_px = 0;
  draw();
  long f = fills, px = fill_px, bl = blend_px;
  const int n = 20;
  SampleLoad();
  double t0 = CpuMs();
  for (int i = 0; i < n; ++i) { ++frame; draw(); }
  double ms = (CpuMs() - t0) / n;
  SampleLoad();
  printf("%-14s %6.2f ms  %5ld fills  %5.2f Mpx  %5.2f Mpx blended\n", name, ms, f, px / 1e6, bl / 1e6);
  // Budgets: software minui pays per blended pixel, so keep those few.
  assert(ms < 8 || !TimingQuiet());
  assert(bl < 200000);
}

int main() {
  Surface buffer(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buffer.get());
  ScreenRecoveryUI ui;
  auto clear = [] { gr_color(0, 0, 0, 255); cairo_paint(ctx); };
  bench("home", [&] { clear(); ui.DrawDashboard(); });
  ui.home.dashboard = false;
  bench("sub page", [&] {
    clear(); ui.DrawBackdrop(); ui.DrawPageHeader(true, false);
    for (int i = 0; i < 5; ++i) ui.DrawCard(72, 620 + i * 152, 936, 144, i == 1);
    ui.DrawActivity();
  });
  ui.progressBarType = ScreenRecoveryUI::DETERMINATE; ui.op_.Begin(operation::Kind::kInstall, "rom.zip", 0);
  ui.last_step_ = "Installing system"; ui.op_.Step("Installing system");
  bench("install", [&] { clear(); ui.DrawBackdrop(); ui.DrawPageHeader(false, false); ui.DrawInstallHero(); ui.DrawActivity(); });
  // Animation frames between full redraws (what runs at 24 fps now).
  ui.home.dashboard = true;
  ui.progressBarType = ScreenRecoveryUI::EMPTY; ui.op_ = {};
  clear(); ui.DrawDashboard();
  bench("anim idle", [&] { ui.anim_poll_at_ = 1e9; ui.DrawAnimationFrame(false); });
  ui.home.dashboard = false;
  ui.progressBarType = ScreenRecoveryUI::DETERMINATE; ui.op_.Begin(operation::Kind::kInstall, "rom.zip", 0);
  ui.DrawActivity();
  bench("anim install", [&] { ui.anim_poll_at_ = 1e9; ui.DrawAnimationFrame(true); });
  ui.progressBarType = ScreenRecoveryUI::INDETERMINATE; ui.op_.Begin(operation::Kind::kInstall, "rom.zip", 0);
  ui.DrawActivity();
  bench("anim spinner", [&] { ui.anim_poll_at_ = 1e9; ui.DrawAnimationFrame(true); });
  // Console following a finger: one full console page per moved frame.
  ui.progressBarType = ScreenRecoveryUI::EMPTY; ui.op_ = {};
  ui.console_open_ = true;
  ui.console_log_ = "tests/custom/fakeroot/console.log";
  ui.console_read_at_ = 0;
  bench("console drag", [&] {
    ui.console_px_ += 7;
    clear(); ui.DrawBackdrop(); ui.DrawPageHeader(true, false); ui.DrawConsole(); ui.DrawActivity();
  });
  // Paused on a styled install log: markers, xN chips and the jump pill.
  ui.console_log_ = "tests/custom/fakeroot/flash.log";
  ui.console_read_at_ = 0;
  ui.console_lines_.clear();
  ui.console_size_ = -1;
  ui.console_px_ = 400;
  bench("console paused", [&] {
    ui.console_px_ += 3;
    clear(); ui.DrawBackdrop(); ui.DrawPageHeader(true, false); ui.DrawConsole(); ui.DrawActivity();
  });
  cairo_destroy(ctx);
  ReportTiming("bench");
}
