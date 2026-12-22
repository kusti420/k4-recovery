// Feed errors between the two full draws. Both buffers must retire the old
// progress ink, agree on the failure, and accept a retry immediately.
#include "theme_host.h"

static Surface screens[2];
static void Select(int slot) {
  if (ctx) cairo_destroy(ctx);
  ctx = cairo_create(screens[slot].get());
}

static bool SamePanel(theme::Rect r) {
  for (auto& s : screens) cairo_surface_flush(s.get());
  auto row = [&](int slot, int y) {
    auto* s = screens[slot].get();
    return cairo_image_surface_get_data(s) + y * cairo_image_surface_get_stride(s) + 4 * r.x;
  };
  for (int y = r.y; y < r.y + r.h; ++y)
    if (memcmp(row(0, y), row(1, y), 4 * r.w)) return false;
  return true;
}

int main(int argc, char** argv) {
  char dir[] = "/tmp/k4-errors.XXXXXX";
  if (argc < 2 || !mkdtemp(dir)) return 2;
  for (auto& s : screens)
    s.reset(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  const auto file = std::string(dir) + "/harness.progress";
  int checks = 0, hits = 0;
  for (int i = 1; i < argc; ++i) {
    const std::string id = argv[i];
    ScreenRecoveryUI ui;
    if (!LoadThemeHost(ui, "themes/" + id, id)) return 2;
    ui.tmp_dir_ = dir;
    ui.sideload_path_ = std::string(dir) + "/sideload.progress";
    if (ui.RainOn()) FreezeRain(ui);
    for (bool console : {false, true}) {
      ui.home.dashboard = !console;
      ui.console_open_ = ui.install_console_ = console;
      ui.installer_out_ = {"K4_UN1CA", "Galaxy A52s 5G"};
      ++ui.installer_gen_;
      ui.op_ = {};
      ui.arbiter_ = {};
      ui.first_error_.clear();
      frame = 96;
      auto publish = [&](const char* state, int age = 0) {
        std::ofstream out(file);
        out << wall_now() - age << " 99 1048576 1048576 " << state << " update.zip\n";
        out.close();
        assert(out);
      };
      auto draw = [&] {
        ui.spans.clear();
        gr_color(0, 0, 0, 255);
        cairo_paint(ctx);
        if (!console) return ui.DrawDashboard();
        ui.page_name_ = "Console";
        ui.ConsoleBackgroundKey();
        ui.DrawBackdrop();
        ui.DrawPageHeader(true, false);
        ui.DrawConsoleCard();
        ui.DrawSampledActivity();
        ui.DrawConsole();
      };
      auto check = [&](bool ok, const char* event) {
        ++checks;
        if (!ok) {
          ++hits;
          fprintf(stderr, "%s %s: %s (%s, state %d)\n", id.c_str(), console ? "console" : "home",
                  event, ui.activity_.label.c_str(), ui.activity_.state);
        }
      };
      auto start = [&](const char* label) {
        Select(0);
        draw();
        check(ui.activity_.state == 1 && ui.activity_.label == label, "active transfer or retry");
        ui.full_pending_ = 1;
      };
      auto error = [&](const char* label) {
        for (int slot : {1, 0}) {
          Select(slot);
          ++frame;
          ui.DrawOwedFrame(draw);
          check(ui.activity_.label == label && ui.activity_.state == 3 && !ui.activity_.pulse, label);
        }
        check(!ui.full_pending_, "both buffers updated");
        const auto rect = ui.theme_.is_default() ? theme::Rect{52, 1990, 976, 360} : ui.act_rect_;
        bool visible = false;
        for (const auto& span : ui.spans) {
          if (span.y >= rect.y && span.y < rect.y + rect.h &&
              Lower(span.text).find(Lower(label)) != std::string::npos) visible = true;
        }
        check(visible, "failure label missing from panel");
        check(!ui.activity_.show_percent, "error must replace the progress readout");
        check(SamePanel(rect), "error ink must agree between buffers");
        if (const char* out = getenv("ERROR_OUT")) {
          std::string name = std::string(out) + "/" + id + (console ? "-console-" : "-home-") + label + ".png";
          Surface panel(cairo_surface_create_for_rectangle(screens[0].get(), rect.x, rect.y, rect.w, rect.h),
                        cairo_surface_destroy);
          if (cairo_surface_write_to_png(panel.get(), name.c_str()) != CAIRO_STATUS_SUCCESS) exit(2);
        }
      };
      publish("Verifying");
      start("Verifying");
      publish("Failed");
      error("Failed");
      frame += 20 * 24;
      draw();
      check(ui.activity_.state == 3 && ui.activity_.label == "Failed", "failure expired early");
      frame += 3 * 24;
      draw();
      check(ui.activity_.label != "Failed" && ui.activity_.state != 2, "expiry invented a result");
      publish("Running", 10);
      start("Running");
      frame += 24;  // wall time crosses the stale heartbeat threshold
      error("Stalled");
      publish("Verifying");
      start("Verifying");
      publish("Verifying", 11);
      error("Stalled");
      publish("Running");
      start("Running");
      unlink(file.c_str());
      ui.op_.Begin(operation::Kind::kInstall, "update.zip", now());
      ui.op_.Progress(80);
      start("Working");
      ui.first_error_ = "ERROR: Wrong device";
      ui.installer_out_.push_back(ui.first_error_);
      ++ui.installer_gen_;
      ui.op_.End(false, "Install failed", now());
      error("Install failed");
      frame += 24 * 60;
      draw();
      check(ui.activity_.state == 3 && ui.activity_.detail == ui.first_error_, "failure reason retained");
      ui.op_.Begin(operation::Kind::kInstall, "retry.zip", now());
      ui.first_error_.clear();
      ui.arbiter_.RetireError();
      start("Working");
    }
  }
  cairo_destroy(ctx);
  rmdir(dir);
  printf("Error transitions: %d themes, %d checks, %d hits\n", argc - 1, checks, hits);
  return hits != 0;
}
