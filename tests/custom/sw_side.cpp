// One recovery process across storage install, sideload, retry and cancel.
// Use the actual console writers extracted by installer_paths.sh. A fresh UI
// per page would miss stale results and retained transfer ink.
#include "theme_host.h"
#include "recovery_ui/install_console.h"
#include "recovery_ui/install_ux.h"
#include "recovery_ui/ui_print.h"

#define LOG(x) std::ostream(nullptr)
struct RouteUI : ScreenRecoveryUI {
  enum class OperationKind { kInstall, kWipe, kTask };
  double fling_v_ = 0;
  int console_bg_uses_ = 0;
  std::string console_bg_key_;
  bool command_preview_ = false;
  void ShowText(bool visible) { show_text = visible; }
  void Print(const char*, ...) {}
  bool stale_wait = false;
  void update_screen_locked() {
    activity_ = ComputeActivity();
    stale_wait |= activity_.label == "Waiting for adb sideload from PC" && install_console_;
  }
  void SideloadWaiting(...) {}  // the old UI had no event
#include "installer_paths.inc"
};

static std::string source(const char* path) {
  std::ifstream in(path);
  if (!in) std::abort();
  return {std::istreambuf_iterator<char>(in), {}};
}

int main(int argc, char** argv) {
  using namespace install_ux;
  char dir[] = "/tmp/k4-side.XXXXXX";
  if (argc < 2 || !mkdtemp(dir)) return 2;
  const std::string side = std::string(dir) + "/sideload.progress";
  const std::string out = getenv("SW_SIDE_OUT") ? getenv("SW_SIDE_OUT") : "";
  Surface buf(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buf.get());
  int checks = 0, hits = 0, renders = 0;
  std::string id = "route";
  auto check = [&](bool ok, const std::string& name) {
    ++checks;
    if (!ok) ++hits, fprintf(stderr, "FAIL %s: %s\n", id.c_str(), name.c_str());
  };
  const auto adb = source("install/adb_install.cpp");
  const auto sd = source("install/fuse_install.cpp");
  check(sd.find("InstallPackage(package.get(), path,") != std::string::npos, "SD loses selected package name");
  const auto timeout = adb.find("sideload_round.fuse_timeout = true;");
  check(timeout != std::string::npos && adb.find("ui->CancelWaitKey();", timeout) < adb.find("break;", timeout),
        "FUSE timeout strands the waiting menu");
  for (const char* alias : {"waiting", "again"}) {
    const auto write = adb.find(std::string("sideload_status::" "Write(") + alias + ");");
    check(write != std::string::npos && adb.find("ui->SideloadWaiting(true);", write) < adb.find('}', write),
          std::string(alias) + " must start a new sideload");
  }
  const auto cancel = adb.find("if (s.state == \"Waiting\")");
  check(cancel != std::string::npos && adb.find("ui->SideloadWaiting(false);", cancel) < adb.find('}', cancel),
        "cancel must retire Waiting");
  const auto screen = source("recovery_ui/screen_ui.cpp");
  const auto input = source("recovery_ui/ui.cpp");
  check(adb.find("if (!wait_again)") < cancel, "timeout must not clear Waiting before retry");
  check(input.find("if (sideload_wake_") < input.find("// Drop the first key"), "wake survives screen off");
  check(screen.find("SideloadWakePending()", screen.find("void ScreenRecoveryUI::ShowConsole(")) <
        screen.find("void ScreenRecoveryUI::ShowConsole(") + 600, "wake before ShowConsole");
  check(adb.find("ui->CancelWaitKey();", adb.find("std::thread listener_thread")) <
        adb.find("listener_thread.join();"), "listener exit wakes menu");
  const auto listener = adb.find("std::thread listener_thread");
  check(adb.find("reader(sideload_round.menu_mutex)") < listener &&
        adb.find("reader.unlock();", listener) < adb.find("listener_thread.join();") &&
        adb.find("handoff(sideload_round.menu_mutex)") < adb.find("*result = InstallPackage("),
        "listener prompt must wait for waiting menu teardown");
  check(screen.find("SideloadWakePending()", screen.find("while (chosen_item < 0)")) <
        screen.find("action = key_handler(evt.key(), visible)"), "wake must bypass hidden menu key filtering");
  for (int i = 1; i < argc; ++i) {
    id = argv[i];
    frame = 100;
    RouteUI ui;
    ui.tmp_dir_ = dir;
    ui.sideload_path_ = side;
    ui.home.dashboard = false;
    ui.progressBarType = ScreenRecoveryUI::EMPTY;
    ui.show_text = true;
    if (!LoadThemeHost(ui, "themes/" + id, id)) return 2;
    auto draw = [&](const std::string& stage, const std::string& label, Link link = Link::kUnknown) {
      ++renders;
      ++frame;
      ui.spans.clear();
      ui.icons.clear();
      gr_color(0, 0, 0, 255);
      cairo_paint(ctx);
      ui.DrawBackdrop();
      if (ui.console_open_) {
        ui.page_name_ = "Console";
        ui.DrawPageHeader(true, false);
        ui.DrawConsoleCard();
        ui.DrawActivity();
        ui.DrawConsole();
        check(ui.install_console_ && ui.console_lines_.size() == 1 &&
              !ui.installer_out_.empty() && ui.console_lines_.front().text == ui.installer_out_.front(), stage + " installer output");
      } else {
        const auto headers = SideloadHeaders(link);
        ui.page_name_ = ScreenRecoveryUI::PageNameOf(headers);
        ui.page_items_ = {"Cancel"};
        ui.DrawPageHeader(true, false);
        int y = kPageTop + ui.DrawPageHeadings(64, kPageTop, headers) + 12;
        check(y + 144 < kActivityTop, stage + " cancel obscured");
        if (ui.theme_.is_default()) ui.DrawCard(112, y, 856, 144, 1);
        else ui.DrawRowThemed(112, y, 856, 144, 1);
        ui.DrawMenuRow(112, y, 856, 144, "Cancel", true);
        ui.DrawActivity();
      }
      check(ui.activity_.label == label, stage + " expected " + label + ", saw " + ui.activity_.label);
      for (const auto& s : ui.spans) if (s.cut || s.x < 0 || s.y < 0) check(false, stage + " cut " + s.text);
      if (!out.empty() && cairo_surface_write_to_png(buf.get(), (out + "/" + id + "-" + stage + ".png").c_str()))
        std::abort();
    };
    auto begin = [&](const std::string& name) {
      ui.BeginOperation(RouteUI::OperationKind::kInstall, name);
      check(ui.install_console_ && ui.console_open_ && ui.installer_out_.empty(), "new console");
      ui.InstallerPrint(name);
      ui.op_.Progress(60);
    };
    auto wait = [&](Link link, const char* stage) {
      sideload_status::Write({"Waiting", "", ""}, side.c_str(), wall_now());
      const bool previous_overlay = ui.install_console_;
      ui.SideloadWaiting(true);
      check(!previous_overlay || ui.install_console_, "Log flash before Waiting menu");
      check(!ui.stale_wait, "stale installer visible during Waiting");
      ui.stale_wait = false;
      ui.EnterSideloadWaitingLocked();
      install_console::EnterMenu(ui.console_open_, ui.install_console_);
      ui.update_screen_locked();
      draw(stage, "Waiting for adb sideload from PC", link);
    };
    begin("SD.zip");
    draw("sd-install", "Working");
    ui.EndOperation(true, "Install complete");
    draw("sd-done", "Install complete");
    check(ui.activity_.detail == "SD.zip", "original SD name");
    wait(LinkFor(0), "unplugged");
    wait(LinkFor(1), "connected");
    Link link = Link::kUnknown;
    check(AfterSideload(false, true, true, true, false, &link) == Next::kWaitAgain && link == Link::kNotSent,
          "timeout retry");
    wait(link, "timeout");
    begin("first.zip");
    ui.SideloadWaiting(true);
    check(ui.install_console_ && !ui.installer_out_.empty(), "late wait interrupted active install");
    sideload_status::Write({"Receiving", "first.zip", "", 55, 100}, side.c_str(), wall_now());
    draw("receiving", "Working");
    ui.EndOperation(false, "failed");
    draw("failed", "Install failed");
    sideload_status::Clear(side.c_str());
    check(AfterSideload(false, true, false, false, false, &link) == Next::kWaitAgain && link == Link::kLost,
          "lost cable retry");
    wait(link, "lost");
    frame += 72;
    draw("reconnected", "Waiting for adb sideload from PC", LinkFor(1));
    begin("second.zip");
    draw("retry", "Working");
    ui.EndOperation(true, "Install complete");
    sideload_status::Clear(side.c_str());
    ui.ShowText(false);
    draw("reboot", "Install complete");
    check(AfterSideload(true, true, false, false, false, &link) == Next::kDone, "success exits");
    check(AfterSideload(false, true, false, true, false, &link) == Next::kDone, "bad package exits");
    ui.ShowText(true);
    wait(LinkFor(1), "cancel");
    check(AfterSideload(false, false, false, false, true, &link) == Next::kDone, "cancel exits");
    sideload_status::Clear(side.c_str());
    ui.SideloadWaiting(false);
    check(ui.ComputeActivity().state == 0, "cancel leaves stale transfer");
    ui.console_open_ = true;
    ui.host_sideload_wake_ = true;
    begin("during-console.zip");
  }
  cairo_destroy(ctx);
  if (rmdir(dir)) return 2;
  printf("SD/sideload: %d themes %d renders %d checks %d hits\n", argc - 1, renders, checks, hits);
  return hits != 0;
}
