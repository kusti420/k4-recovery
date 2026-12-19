// ADB sideload started from /cache/recovery/command (--sideload, --sideload_auto_reboot) or
// the menu: the Activity panel must show every phase. The status lines are written with the
// same functions adb_install.cpp (Waiting), fuse_sideload.cpp (Receiving) and install.cpp
// (Done / Failed) use; the screen reads them through ComputeActivity.
#include <cstdio>
#include <string>
#include "mock_ui.h"
#include "oscillation.h"

// Every frame of a 2 s step, through the oscillation check (a panel that flips
// back and forth between the phases is a flicker even when each phase is right).
static oscillation::Check osc;
static void Advance(ScreenRecoveryUI& ui, int frames) {
  for (int i = 0; i < frames; ++i) {
    ++frame;
    const auto a = ui.ComputeActivity();
    oscillation::FeedActivity(osc, a, now());
    if (getenv("SIDELOAD_DEBUG")) printf("%7.3f %d %s | %s\n", now(), a.state, a.label.c_str(), a.detail.c_str());
  }
}

static int failures;
static void expect(bool ok, const char* phase, const std::string& what) {
  if (!ok) {
    fprintf(stderr, "FAIL %s: %s\n", phase, what.c_str());
    ++failures;
  }
}

static void render(ScreenRecoveryUI& ui, cairo_surface_t* buf, const std::string& out, bool hero) {
  gr_color(0, 0, 0, 255);
  cairo_paint(ctx);
  ui.DrawBackdrop();
  ui.DrawPageHeader(false, false);
  if (hero) ui.DrawInstallHero();
  ui.DrawActivity();
  cairo_surface_flush(buf);
  if (!out.empty()) assert(!cairo_surface_write_to_png(buf, out.c_str()));
}

int main(int argc, char** argv) {
  const std::string dir = argc > 1 ? argv[1] : "";
  const std::string path = dir.empty() ? "tests/custom/sideload.progress" : dir + "/sideload.progress";
  Surface buffer(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buffer.get());
  ScreenRecoveryUI ui;
  ui.sideload_path_ = path;
  ui.home.dashboard = false;  // the "ADB Sideload / Cancel" menu, not the home tiles
  auto png = [&](const char* name) { return dir.empty() ? std::string() : dir + "/" + name + ".png"; };
  sideload_status::Clear(path.c_str());
  {
    // Recovery and minadbd write the status from two processes: neither may use
    // (truncate, rename away) a temp file the other is still writing.
    const std::string other = path + ".tmp";
    FILE* f = fopen(other.c_str(), "w");
    fputs("half a line of the other writer", f);
    fclose(f);
    sideload_status::Status s;
    s.state = "Waiting";
    sideload_status::Write(s, path.c_str(), wall_now());
    std::string left;
    if (FILE* g = fopen(other.c_str(), "r")) {
      char b[64] = {};
      left = fgets(b, sizeof(b), g) ? b : "";
      fclose(g);
    }
    expect(left == "half a line of the other writer", "two writers", "another writer's temp file was taken over");
    unlink(other.c_str());
    sideload_status::Clear(path.c_str());
  }

  for (bool hero : {false, true}) {  // --sideload shows text; --sideload_auto_reboot does not
    const char* mode = hero ? "auto_reboot" : "sideload";
    ui.show_text = !hero;
    ui.progressBarType = ScreenRecoveryUI::EMPTY; ui.op_ = {};
    ui.current_icon_ = ScreenRecoveryUI::EMPTY;
    ui.first_error_.clear();
    ui.last_step_ = "to the device with \"adb sideload <filename>\"..."; ui.op_.Step("to the device with \"adb sideload <filename>\"...");

    // 1. ApplyFromAdb: waiting for the PC.
    sideload_status::Status s;
    s.state = "Waiting";
    sideload_status::Write(s, path.c_str(), wall_now());
    Advance(ui, 48);  // 2 s on: past the panel hold of the previous phase
    auto a = ui.ComputeActivity();
    expect(a.label == "Waiting for adb sideload from PC", mode, "waiting label: " + a.label);
    expect(a.detail.find("adb sideload") != std::string::npos, mode, "waiting command: " + a.detail);
    expect(a.state == 1, mode, "waiting is active");
    render(ui, buffer.get(), png((std::string(mode) + "-1-waiting").c_str()), hero);

    // 2. minadbd's fuse server: 46% of a 4.6 GiB package received.
    s.state = "Receiving";
    s.total = 4939212390LL;
    s.done = (s.total * 46 + 99) / 100;
    sideload_status::Write(s, path.c_str(), wall_now());
    Advance(ui, 48);  // 2 s on: past the panel hold of the previous phase
    a = ui.ComputeActivity();
    expect(a.label == "Receiving package", mode, "receiving label: " + a.label);
    expect(a.show_percent && a.percent == 46, mode, "receiving percent " + std::to_string(a.percent));
    expect(a.detail.find("46% (2.1 / 4.6 GiB)") != std::string::npos, mode, "receiving detail: " + a.detail);
    render(ui, buffer.get(), png((std::string(mode) + "-2-receiving").c_str()), hero);

    // 3. The installer runs: its newest ui_print line and the install progress.
    ui.progressBarType = ScreenRecoveryUI::DETERMINATE; ui.op_.Begin(operation::Kind::kInstall, "rom.zip", 0);
    ui.progressScopeStart = 0.25;
    ui.progressScopeSize = 0.5;
    ui.progress = 0.5; ui.op_.Progress(static_cast<int>((0.5) * 100));
    ui.last_step_ = "Patching system image unconditionally..."; ui.op_.Step("Patching system image unconditionally...");
    Advance(ui, 48);  // 2 s on: past the panel hold of the previous phase
    a = ui.ComputeActivity();
    expect(a.detail == ui.last_step_, mode, "install step: " + a.detail);
    expect(a.show_percent && a.percent == 50, mode, "install percent " + std::to_string(a.percent));
    render(ui, buffer.get(), png((std::string(mode) + "-3-installing").c_str()), hero);

    // 4a. The installer aborts: the result names the abort line.
    const std::string abort_line = "E1001: Failed to update system image.";
    expect(sideload_status::IsErrorLine(abort_line), mode, "abort line counts as an error");
    expect(!sideload_status::IsErrorLine(ui.last_step_), mode, "a step is not an error");
    ui.first_error_ = abort_line;
    ui.last_step_ = "Install from ADB complete (status: 1)."; ui.op_.Step("Install from ADB complete (status: 1).");
    s.state = "Failed";
    s.name = "package.zip";
    s.message = "status 1";
    sideload_status::Write(s, path.c_str(), wall_now());
    ui.op_.End(false, "status 1", now());  // install.cpp: the result
    Advance(ui, 48);  // 2 s on: past the panel hold of the previous phase
    a = ui.ComputeActivity();
    expect(a.label == "Install failed" && a.state == 3, mode, "failed label: " + a.label);
    expect(a.detail == abort_line, mode, "failed detail: " + a.detail);
    render(ui, buffer.get(), png((std::string(mode) + "-4-failed").c_str()), hero);

    // 4b. A good install (another run: an operation only moves forward).
    ui.first_error_.clear();
    ui.op_ = {};
    ui.op_.Begin(operation::Kind::kInstall, "package.zip", now());
    ui.op_.End(true, "Install complete", now());
    s.state = "Done";
    s.message.clear();
    sideload_status::Write(s, path.c_str(), wall_now());
    Advance(ui, 48);  // 2 s on: past the panel hold of the previous phase
    a = ui.ComputeActivity();
    expect(a.label == "Install complete" && a.state == 2 && a.percent == 100, mode, "done: " + a.label);
    render(ui, buffer.get(), png((std::string(mode) + "-5-done").c_str()), hero);
  }

  // Install from storage / --update_package: no adb, the installer phases alone.
  sideload_status::Clear(path.c_str());
  ui.show_text = true;
  ui.progressBarType = ScreenRecoveryUI::DETERMINATE; ui.op_.Begin(operation::Kind::kInstall, "rom.zip", 0);
  ui.last_step_ = "Verifying update package..."; ui.op_.Step("Verifying update package...");
  Advance(ui, 48);  // 2 s on: past the panel hold of the previous phase
  auto a = ui.ComputeActivity();
  expect(a.detail == ui.last_step_ && a.show_percent, "storage", "install step: " + a.detail);
  // A stale or garbled status never shows.
  expect(sideload_status::Parse("0 Done 1 1 x", 100000).state.empty(), "parse", "old result expires");
  expect(sideload_status::Parse("5 Receiving 9 4 x", 10).state.empty(), "parse", "done > total rejected");
  expect(sideload_status::Parse("garbage", 10).state.empty(), "parse", "garbage rejected");

  sideload_status::Clear(path.c_str());
  cairo_destroy(ctx);
  if (osc.Report("sideload phases")) ++failures;
  return failures ? 1 : 0;
}
