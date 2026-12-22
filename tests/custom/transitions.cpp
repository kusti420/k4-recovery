// Exercise changes between frames, including the first frame after a drag.
// Comparing only settled frames misses an alternating Paused/Following hint.
#include "theme_host.h"

int main(int argc, char** argv) {
  char dir[] = "/tmp/k4-transition.XXXXXX";
  if (argc < 2 || !mkdtemp(dir)) return 2;
  const std::string push = std::string(dir) + "/adb.progress";
  const std::string side = std::string(dir) + "/sideload.progress";
  int checks = 0, hits = 0;
  Surface buf(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buf.get());
  for (int i = 1; i < argc; ++i) {
    ScreenRecoveryUI ui;
    std::string id = argv[i];
    if (!LoadThemeHost(ui, "themes/" + id, id)) return 2;
    auto check = [&](bool ok, const char* name) {
      ++checks;
      if (!ok) ++hits, fprintf(stderr, "%s: %s [%s]\n", argv[i], name, ui.activity_.label.c_str());
    };
    frame = 100;
    ui.tmp_dir_ = dir;
    ui.sideload_path_ = side;
    ui.home.dashboard = false;
    ui.install_console_ = ui.console_open_ = true;
    ui.installer_out_ = {"9.3.230", "K4_UN1CA", "Galaxy A52s 5G"};
    ++ui.installer_gen_;
    auto draw = [&] {
      gr_color(0, 0, 0, 255);
      cairo_paint(ctx);
      ui.DrawBackdrop();
      ui.page_name_ = "Console";
      ui.DrawPageHeader(true, false);
      ui.DrawConsoleCard();
      ui.DrawActivity();
      ui.DrawConsole();
      cairo_surface_flush(buf.get());
      auto pixels = cairo_image_surface_get_data(buf.get());
      return std::vector<unsigned char>(pixels, pixels + 2400 * cairo_image_surface_get_stride(buf.get()));
    };
    ui.console_px_ = 95;
    const auto dragged = draw();
    check(ui.console_px_ == 0 && dragged == draw(), "short console alternates after drag");
    ui.installer_out_.resize(140, "line");
    ++ui.installer_gen_;
    draw();  // let the appended lines arrive while still following
    ui.console_px_ = 95;
    const auto paused = draw();
    check(ui.console_px_ == 95 && paused == draw(), "long console scroll unstable");
    ui.console_px_ = 0;
    check(paused != draw(), "scroll did not move");
    for (int width : {37, 45, 54, 70, 91, 135, 184}) {
      ui.console_px_ = 0;
      ui.installer_out_.assign(80, std::string(width, 'W'));
      ++ui.installer_gen_;
      draw();
      ui.console_px_ = 95;
      const auto wrapped = draw();
      const auto repeated = draw();
      check(ui.console_px_ == 95 && wrapped == repeated, "wrapped console drifts on redraw");
    }
    ui.install_console_ = false;
    ui.console_log_ = std::string(dir) + "/test.log";
    {
      std::ofstream log(ui.console_log_);
      for (int j = 0; j < 80; ++j) log << j << std::string(135, 'W') << "\n";
    }
    ui.console_px_ = 0;
    ui.console_lines_.clear();
    ui.console_read_at_ = 0;
    draw();
    ui.console_px_ = 95;
    const auto log_frame = draw();
    const auto repeated_log = draw();
    check(ui.console_px_ == 95 && log_frame == repeated_log, "wrapped LOG drifts on redraw");
    // The full LOG rolls at 512 KiB. Evicting old rows must not move
    // the still-visible ones, even for wrapped and repeated messages.
    {
      std::ofstream log(ui.console_log_);
      for (int j = 0; j < 5000; ++j) log << j << std::string(135, 'W') << "\n";
    }
    ui.console_px_ = 0;
    ui.console_read_at_ = 0;
    draw();
    const int pitch = ui.console_line_h_;
    ui.console_px_ = pitch * 70 + 7;
    auto visible = [&] {
      ui.console_read_at_ = 0;
      draw();
      std::vector<std::string> lines;
      const int end = static_cast<int>(ui.console_lines_.size()) - ui.console_scroll_;
      for (int j = end - ui.console_rows_; j < end; ++j) lines.push_back(ui.console_lines_.at(j).text);
      return lines;
    };
    const auto anchor = visible();
    for (int j = 0; j < 3; ++j) {
      std::ofstream log(ui.console_log_, std::ios::app);
      for (int k = 0; k < 10; ++k)
        log << j << ":" << (j == 1 ? 0 : k) << std::string(135, 'X') << "\n";
      log.close();
      check(visible() == anchor && static_cast<int>(ui.console_px_) % pitch == 7,
            "paused LOG moved on rolling append");
    }
    ui.console_px_ = 0;
    check(visible() != anchor && ui.console_px_ == 0, "jump to latest after rollover");
    unlink(ui.console_log_.c_str());
    ui.console_px_ = 0;
    ui.console_open_ = false;
    ui.cred_open_ = true;
    ui.cred_title_ = "Unlock data";
    ui.cred_msg_ = "Enter the screen lock PIN";
    ui.DrawCredential();
    ui.cred_open_ = false;
    ui.home.dashboard = true;
    ui.DrawDashboard();
    auto sample = [&] { ui.activity_ = ui.ComputeActivity(); };
    auto write_push = [&](const char* state, int age) {
      std::ofstream(push) << wall_now() - age << " 50 512 1024 " << state << " a.bin\n";
      sample();
    };
    write_push("Running", 0);
    check(ui.activity_.state == 1, "push missing");
    write_push("Running", 11);
    frame += 60;
    sample();
    check(ui.activity_.label == "Push stalled" && ui.activity_.state != 2, "stalled push became success");
    write_push("Failed", 0);
    check(ui.activity_.state == 3, "push failure shown as running");
    unlink(push.c_str());
    sample();
    check(ui.activity_.state == 3, "push failure lost during hold");
    sideload_status::Write({"Receiving", "rom.zip", "", 512, 1024, 0}, side.c_str(), wall_now());
    sample();
    const auto receiving = ui.activity_;
    check(receiving.label == "Receiving rom.zip", "sideload missing");
    unlink(side.c_str());
    sample();
    check(!ui.ActivityChanged(receiving), "receiving reverted to waiting");
    ui.op_.Begin(operation::Kind::kInstall, "rom.zip", now());
    sample();
    check(ui.activity_.label == "Working", "install did not take ownership");
    ui.op_.End(true, "Done", now());
    sample();
    check(ui.activity_.label == "Install complete", "result missing");
    ui.home.dashboard = false;
    ui.page_name_ = "Reboot";
    ui.DrawBackdrop();
    ui.DrawPageHeader(true, false);
    ui.DrawActivity();
    check(ui.activity_.label == "Install complete", "result lost on reboot page");
  }
  cairo_destroy(ctx);
  rmdir(dir);
  printf("transitions: %d themes, %d checks, %d hits\n", argc - 1, checks, hits);
  return hits ? 1 : 0;
}
