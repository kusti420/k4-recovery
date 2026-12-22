// The install Console shows what the installer prints and nothing else (owner,
// 2026-12-20: "the shit installer prints thats what i wanna see. not the whole
// log"). Before: the install console was a tail of /tmp/recovery.log, so the
// recovery's own lines (Supported API, Finding/Verifying update package,
// Installing update..., I:/E: lines) sat among the installer's output and the
// script's blank lines were dropped.
//
// A real 230 install (traces/*.trace) is replayed through the phone's code,
// copied out of the sources at build time (installer_paths.sh): install.cpp's
// ui_print statement, BeginOperation, EndOperation, InstallerPrint and the
// console reader in dashboard.inc. The recovery's own prints go to the log as
// on the phone. After every event the console must show exactly the installer
// lines printed so far, blank lines included, in order. Activity owns the result.
//
//   installer_console TRACE... [-- OUT_DIR THEME...]   (OUT_DIR: console renders)
#include <cstdarg>
#include <fstream>
#include <sstream>
#include "mock_ui.h"
#include "theme_host.h"
#include "../../recovery_ui/include/recovery_ui/ui_print.h"

#define LOG(x) std::ostream(nullptr)

struct InstallUI : ScreenRecoveryUI {
  enum class OperationKind { kInstall, kWipe, kTask };
  double fling_v_ = 0;
  int console_bg_uses_ = 0;
  std::string console_bg_key_;
  double stamp_ = 0;
  bool command_preview_ = false;
  void update_screen_locked() {}
  void ShowText(bool visible) { show_text = visible; }
  // The phone's Print: the recovery log (stdout is tee'd into it, stamped).
  void Print(const char* fmt, ...) {
    char buf[4096];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (FILE* f = fopen(log_path.c_str(), "a")) {
      std::string s = buf;
      size_t b = 0;
      while (b < s.size()) {
        size_t e = s.find('\n', b);
        if (e == std::string::npos) e = s.size();
        fprintf(f, "[%12.6f] %s\n", stamp_, s.substr(b, e - b).c_str());
        b = e + 1;
      }
      fclose(f);
    }
  }
  std::string log_path;
#include "installer_paths.inc"
};

static int fails = 0;
#define FAIL(...) (fprintf(stderr, __VA_ARGS__), ++fails)

// The console rows put back together into the printed lines (continuation rows
// of a wrapped line join their first row).
static std::vector<std::string> Shown(InstallUI& ui, const std::vector<std::string>& printed) {
  ui.DrawConsole();
  std::vector<std::string> out;
  for (const auto& r : ui.console_lines_) {
    if (r.first || out.empty()) out.push_back(r.text);
    else {
      // BreakLine discards spaces at a word boundary. A break inside a
      // fingerprint or after a slash introduces no separator.
      if (out.size() <= printed.size()) {
        const auto& original = printed[out.size() - 1];
        while (out.back().size() < original.size() && original[out.back().size()] == ' ')
          out.back() += ' ';
      }
      out.back() += r.text;
    }
  }
  return out;
}

static std::string Rtrim(std::string s) {
  while (!s.empty() && s.back() == ' ') s.pop_back();
  return s;
}

static void Render(InstallUI& ui, const std::string& out, const std::string& name) {
  Surface buf(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  cairo_t* old = ctx;
  ctx = cairo_create(buf.get());
  cairo_set_source_rgb(ctx, 0, 0, 0);
  cairo_paint(ctx);
  ui.console_lines_.clear();
  ui.DrawBackdrop();
  ui.page_name_ = "Console";
  ui.DrawPageHeader(true, false);
  ui.DrawConsoleCard();
  ui.DrawActivity();
  ui.DrawConsole();
  cairo_surface_flush(buf.get());
  if (cairo_surface_write_to_png(buf.get(), (out + "/" + name + ".png").c_str()) != CAIRO_STATUS_SUCCESS)
    FAIL("cannot write %s\n", name.c_str());
  cairo_destroy(ctx);
  ctx = old;
}

int main(int argc, char** argv) {
  std::vector<std::string> traces, themes;
  std::string out;
  bool after = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--") after = true;
    else if (after && std::string(argv[i - 1]) == "--") out = a;
    else (after ? themes : traces).push_back(a);
  }
  if (traces.empty()) return 2;
  if (themes.empty()) themes.push_back("default");
  Surface scratch(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(scratch.get());
  char tmpl[] = "/tmp/instcons.XXXXXX";
  if (!mkdtemp(tmpl)) return 2;
  const std::string dir = tmpl;
  for (const auto& id : themes) {
    // Previous failure may still be held by the panel, or have aged out.
    for (int delay : {-1, 0, 120}) {
      InstallUI ui;
      if (!LoadThemeHost(ui, "themes/" + id, id)) return 2;
      ui.menu_ = nullptr;
      if (delay >= 0) {
        ui.current_icon_ = ScreenRecoveryUI::ERROR;
        ui.first_error_ = "Installation aborted.";
        ui.activity_ = ui.ComputeActivity();
        if (ui.activity_.state != 3) FAIL("%s: missing seed error\n", id.c_str());
        frame += delay;
      }
      ui.BeginOperation(InstallUI::OperationKind::kInstall, "next.zip");
      if (ui.ComputeActivity().state != 1 || !ui.first_error_.empty())
        FAIL("%s: stale failure on next install, delay %d\n", id.c_str(), delay);
    }
    for (bool start : {false, true}) {
      InstallUI ui;
      if (!LoadThemeHost(ui, "themes/" + id, id)) return 2;
      ui.menu_ = nullptr;
      ui.BeforeUnlock();
      ui.cred_open_ = true;
      ui.DrawCredential();
      ui.EndCredential();
      if (ui.cred_open_ || !ui.console_open_ || !ui.install_console_)
        FAIL("%s: unlock exposed diagnostics before package setup\n", id.c_str());
      if (start) {
        ui.BeginOperation(InstallUI::OperationKind::kInstall, "rom.zip");
        ui.EndOperation(true, "Done");
      }
      ui.FinishPreview();
      if (ui.console_open_ != start || ui.install_console_ != start)
        FAIL("%s: wrong console ownership on %s\n", id.c_str(), start ? "reboot" : "setup failure");
    }
  }
  for (const auto& path : traces) {
    const std::string name = path.substr(path.find_last_of('/') + 1, path.rfind('.') - path.find_last_of('/') - 1);
    for (const auto& id : themes) {
      InstallUI ui;
      if (!LoadThemeHost(ui, "themes/" + id, id)) return FAIL("%s: theme does not load\n", id.c_str()), 1;
      ui.log_path = dir + "/recovery.log";
      unlink(ui.log_path.c_str());
      std::ifstream f(path);
      std::string line;
      std::vector<std::string> printed;  // the installer's lines so far
      bool begun = false, ended = false, failed = false;
      int checks = 0;
      while (std::getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream in(line);
        double t;
        std::string src, cmd, args;
        in >> t >> src >> cmd;
        std::getline(in, args);
        if (!args.empty() && args[0] == ' ') args.erase(0, 1);
        ui.stamp_ = t;
        if (src == "side" && cmd == "Clear") {
          // install.cpp: InstallPackage begins the operation first.
          ui.BeginOperation(InstallUI::OperationKind::kInstall, "package.zip");
          ui.console_log_ = ui.log_path;  // where the phone's Print goes
          if (!ui.console_open_ || !ui.install_console_) FAIL("installer console did not open by default\n");
          begun = true;
        } else if (src == "ui" && cmd == "InstallStatus") {
          ui.InstallStatus(args);
        } else if (src == "ui" && cmd == "Print") {
          ui.Print("%s\n", args.c_str());
        } else if (src == "upd" && cmd == "ui_print") {
          // The updater's command line on the pipe: "ui_print <text>".
          const std::string cmdline = args.empty() ? "ui_print" : "ui_print " + args;
          ui.UpdaterUiPrint(cmdline, cmdline.find(' '));
          printed.push_back(Rtrim(args));
        } else if (src == "side" && (cmd == "Done" || cmd == "Failed")) {
          failed = cmd == "Failed";
          ui.EndOperation(!failed, failed ? "failed" : "done");
          ended = true;
        } else {
          continue;
        }
        if (!begun) continue;
        ui.console_read_at_ = 0;  // read now, as a later frame would
        const auto shown = Shown(ui, printed);
        std::vector<std::string> want = printed;
        ++checks;
        if (shown != want) {
          FAIL("%s %s at %.4f (%s %s): console shows %zu lines, the installer printed %zu\n", name.c_str(), id.c_str(), t,
               src.c_str(), cmd.c_str(), shown.size(), want.size());
          for (size_t i = 0; i < std::max(shown.size(), want.size()) && i < 12; ++i)
            fprintf(stderr, "  shown [%s]  printed [%s]\n", i < shown.size() ? shown[i].c_str() : "-",
                    i < want.size() ? want[i].c_str() : "-");
          break;
        }
      }
      if (!ended) FAIL("%s: the trace has no result\n", name.c_str());
      if (!out.empty()) Render(ui, out, name + "-" + id);
      if (ended) {
        ui.UpdaterUiPrint("ui_print late", 8);
        if (Shown(ui, printed) != printed) FAIL("late output changed the completed install\n");
        ui.BeginOperation(InstallUI::OperationKind::kInstall, "next.zip");
        if (!Shown(ui, {}).empty()) FAIL("previous installer text survived the next begin\n");
      }
      printf("%s %s: %d checks, %zu installer lines\n", name.c_str(), id.c_str(), checks, printed.size());
    }
  }
  unlink((dir + "/recovery.log").c_str());
  rmdir(dir.c_str());
  return fails ? 1 : 0;
}
