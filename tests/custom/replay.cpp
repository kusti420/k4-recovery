// Replay real installs through the real Activity and arbiter code (owner,
// 2026-12-19: four flicker reports while every check was green, because no host
// test ever fed a real installer's progress stream).
//
// A trace (tests/custom/traces/*.trace, made by extract.py from a recovery log)
// lists the recovery's own steps and the update-binary's command stream with
// their timing. The progress, background and print bodies are copied out of
// screen_ui.cpp at build time (screen_progress.sh), the progress file and
// sideload status are written as the phone writes them, and the clock is the
// simulated frame clock (24 fps): ComputeActivity, the PanelArbiter and the
// timed advance of ProgressThreadLoop run every frame. Every visible attribute
// goes through the oscillation check (oscillation.h); in each theme the install
// page is rendered whenever what it shows may have changed, and the Activity
// panel's and the hero's colours are checked the same way.
//
//   replay [--quiet] TRACE... -- THEME...
// Exit 1 on any oscillation. REPLAY_DEBUG=1 prints every Activity change.
#include <cstdarg>
#include <fstream>
#include <sstream>
#include "theme_host.h"
#include "oscillation.h"

namespace android::base {
inline void StringAppendV(std::string* dst, const char* fmt, va_list ap) {
  char buf[4096];
  vsnprintf(buf, sizeof(buf), fmt, ap);
  *dst += buf;
}
inline std::vector<std::string> Split(const std::string& s, const std::string& delims) {
  std::vector<std::string> out;
  size_t b = 0;
  for (size_t i = 0; i <= s.size(); ++i)
    if (i == s.size() || delims.find(s[i]) != std::string::npos) out.push_back(s.substr(b, i - b)), b = i + 1;
  return out;
}
}  // namespace android::base

struct ReplayUI : ScreenRecoveryUI {
  enum { INSTALLING_UPDATE = 20, NO_COMMAND, NONE };
  struct { void Release() {} } page_hold_;
  Surface progress_bar_empty_ = load("res-xxhdpi/images/progress_empty.png");
  double progressScopeTime = 0, progressScopeDuration = 0;
  bool text_shown = false;  // ShowText: the LOG page instead of the install page
  void update_progress_locked() { FeedOperationProgress(); }
  void update_screen_locked() {}
#include "screen_progress.inc"
  void Print(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    PrintV(fmt, false, ap);
    va_end(ap);
  }
};

struct Event { double t; std::string src, cmd, args; };

static std::vector<Event> LoadTrace(const std::string& path) {
  std::ifstream f(path);
  std::vector<Event> out;
  std::string line;
  while (std::getline(f, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::istringstream in(line);
    Event e;
    in >> e.t >> e.src >> e.cmd;
    std::getline(in, e.args);
    if (!e.args.empty() && e.args[0] == ' ') e.args.erase(0, 1);
    out.push_back(e);
  }
  return out;
}

static int Icon(const std::string& s) {
  if (s == "INSTALLING_UPDATE") return ReplayUI::INSTALLING_UPDATE;
  if (s == "ERASING") return ScreenRecoveryUI::ERASING;
  if (s == "ERROR") return ScreenRecoveryUI::ERROR;
  if (s == "NO_COMMAND") return ReplayUI::NO_COMMAND;
  return ReplayUI::NONE;
}
static int Type(const std::string& s) {
  return s == "DETERMINATE" ? ScreenRecoveryUI::DETERMINATE
         : s == "INDETERMINATE" ? ScreenRecoveryUI::INDETERMINATE : ScreenRecoveryUI::EMPTY;
}

// Background writers: what other processes write to the files the panel reads,
// modelled from their code, not from UI calls (2026-12-19: fuse_sideload.cpp's
// report_received and install.cpp both write the sideload status).
// fuse_sideload.cpp: a block fetched for the first time adds to |received| and
// writes "Receiving" when the whole percent or the second changed.
struct FuseProvider {
  static constexpr int kBlocks = 1000;
  bool on = false;
  std::vector<bool> fetched;
  long long received = 0;
  int reported_percent = -1;
  long reported = -1;
  std::string name;
  void Start(const std::string& n, const std::string& path) {
    on = true, name = n, fetched.assign(kBlocks, false), received = 0, reported_percent = -1, reported = -1;
    Report(path, true);
  }
  void Read(double from, double to, const std::string& path) {
    if (!on) return;
    for (int b = std::max(0, static_cast<int>(from * kBlocks)); b < std::min(kBlocks, static_cast<int>(to * kBlocks + 0.5)); ++b)
      if (!fetched[b]) fetched[b] = true, ++received, Report(path, false);
  }
  void Report(const std::string& path, bool force) {
    const long now_s = static_cast<long>(wall_now());
    const int percent = static_cast<int>(received * 100 / kBlocks);
    if (!force && percent == reported_percent && now_s == reported) return;
    reported = now_s, reported_percent = percent;
    sideload_status::Status s;
    s.state = "Receiving", s.done = received, s.total = kBlocks, s.name = name;
    sideload_status::Write(s, path.c_str(), wall_now());
  }
};
static FuseProvider fuse;

static void Apply(ReplayUI& ui, const Event& e) {
  if (e.src == "ui") {
    if (e.cmd == "SetBackground") ui.SetBackground(Icon(e.args));
    else if (e.cmd == "SetProgressType") ui.SetProgressType(Type(e.args));
    else if (e.cmd == "ShowProgress") { float a = 0, b = 0; sscanf(e.args.c_str(), "%f %f", &a, &b); ui.ShowProgress(a, b); }
    else if (e.cmd == "SetProgress") ui.SetProgress(std::stof(e.args));
    else if (e.cmd == "InstallStatus") ui.InstallStatus(e.args);
    else if (e.cmd == "Print") ui.Print("%s\n", e.args.c_str());
    else if (e.cmd == "ShowText") ui.text_shown = e.args == "1";
  } else if (e.src == "pkg" && e.cmd == "SetProgress") {
    ui.SetProgress(std::stof(e.args));
  } else if (e.src == "upd") {  // install.cpp's pipe loop
    if (e.cmd == "progress") {
      double fraction = 0;
      int seconds = 0;
      sscanf(e.args.c_str(), "%lf %d", &fraction, &seconds);
      ui.ShowProgress(fraction * (1 - ReplayUI::VERIFICATION_PROGRESS_FRACTION), seconds);
    } else if (e.cmd == "set_progress") {
      ui.SetProgress(std::stod(e.args));
    } else if (e.cmd == "ui_print") {
      ui.InstallerPrint(e.args);
    } else if (e.cmd == "clear_display") {
      ui.SetBackground(ReplayUI::NONE);
    }
  } else if (e.src == "fuse") {
    if (e.cmd == "start") fuse.Start(e.args, ui.sideload_path_);
    else if (e.cmd == "stop") fuse.on = false;
    else if (e.cmd == "read") { double a = 0, b = 0; sscanf(e.args.c_str(), "%lf %lf", &a, &b); fuse.Read(a, b, ui.sideload_path_); }
  } else if (e.src == "side" && e.cmd == "Clear") {  // install.cpp: a new install drops an old result
    std::string line;
    if (FILE* f = fopen(ui.sideload_path_.c_str(), "r")) {
      char b[384] = {};
      if (fgets(b, sizeof(b), f)) line = b;
      fclose(f);
    }
    const auto old = sideload_status::Parse(line, wall_now());
    if (old.state == "Done" || old.state == "Failed") sideload_status::Clear(ui.sideload_path_.c_str());
    // install.cpp at the same point: the install operation begins (operation.h).
    ui.op_.Begin(operation::Kind::kInstall, "package.zip", now());
  } else if (e.src == "side") {
    std::istringstream in(e.args);
    sideload_status::Status s;
    s.state = e.cmd;
    in >> s.done >> s.total >> s.name;
    // A recorded result (older recoveries wrote it into the status file):
    // install.cpp now only ends the operation.
    if (s.state == "Done" || s.state == "Failed") {
      ui.op_.End(s.state == "Done", s.state, now());
      // adb_install.cpp: the handler returns right after InstallPackage and
      // clears the transfer status (sideload_round.installed).
      std::string line;
      if (FILE* f = fopen(ui.sideload_path_.c_str(), "r")) {
        char b[384] = {};
        if (fgets(b, sizeof(b), f)) line = b;
        fclose(f);
      }
      if (sideload_status::Parse(line, wall_now()).state == "Receiving") sideload_status::Clear(ui.sideload_path_.c_str());
    }
    else sideload_status::Write(s, ui.sideload_path_.c_str(), wall_now());
  } else if (e.src == "op") {  // BeginOperation / EndOperation (wipe_data.cpp, wipe_device.cpp, flash, backup)
    if (e.cmd == "Begin") ui.op_.Begin(e.args == "wipe" ? operation::Kind::kWipe : e.args == "install" ? operation::Kind::kInstall : operation::Kind::kTask, e.args, now());
    else if (e.cmd == "End") ui.op_.End(e.args == "1", e.args, now());
  } else if (e.src == "file") {  // e.g. "file harness.progress <line>": a progress file the panel reads
    const std::string& name = e.cmd, &body = e.args;
    const std::string path = ui.tmp_dir_ + "/" + name;
    if (body == "-") unlink(path.c_str());
    else if (FILE* f = fopen(path.c_str(), "w")) fprintf(f, "%ld %s\n", static_cast<long>(wall_now()), body.c_str()), fclose(f);
  }
}

// The colour a region shows most, coarse (3 bits a channel):
// what a person sees as "the slab is white" or "orange", not the text on it.
static std::string Colours(cairo_surface_t* s, theme::Rect r) {
  cairo_surface_flush(s);
  const unsigned char* d = cairo_image_surface_get_data(s);
  const int stride = cairo_image_surface_get_stride(s);
  std::map<int, long> n;
  const int x1 = std::min(1080, r.x + r.w), y1 = std::min(2400, r.y + r.h);
  for (int y = std::max(0, r.y); y < y1; y += 2)
    for (int x = std::max(0, r.x); x < x1; x += 2) {
      const unsigned char* p = d + y * stride + x * 4;
      ++n[(p[2] >> 5) << 6 | (p[1] >> 5) << 3 | (p[0] >> 5)];
    }
  std::vector<std::pair<long, int>> v;
  long total = 0;
  for (auto& [c, k] : n) v.push_back({ -k, c }), total += k;
  std::sort(v.begin(), v.end());
  // The colour covering most of it: the body, not the glyphs or a growing fill
  // (a second colour crossing a share threshold read as a flip).
  (void)total;
  return v.empty() ? "" : std::to_string(v[0].second);
}

// Exercise the real PrintV path. A console-only replay misses recovery
// diagnostics that leak into the Activity panel between updater lines.
static void CheckPrintOrigins(const std::string& dir) {
  ReplayUI ui;
  ui.tmp_dir_ = dir;
  ui.sideload_path_ = dir + "/sideload.progress";
  ui.op_.Begin(operation::Kind::kInstall, "ROM.zip", now());
  ui.Print("Supported API: 3\n");
  assert(ui.op_.step().empty());
  ui.InstallStatus("Verifying update package...");
  ui.Print("Update package verification took 1.3 s (result 0).\n");
  assert(ui.ComputeActivity().detail == "Verifying update package...");
  assert(ui.installer_out_.empty());
  ui.op_.Progress(25);
  ui.InstallerPrint("  Writing system");
  ui.InstallerPrint("____");
  ui.Print("ERROR:   recovery: unknown command [x]\n");
  const auto running = ui.ComputeActivity();
  assert(running.detail == "Writing system" && running.percent == 25);
  assert(ui.installer_out_.size() == 2 && ui.installer_out_.front() == "  Writing system");
  ui.op_.End(false, "status 1", now());
  const auto failed = ui.ComputeActivity();
  assert(failed.label == "Install failed" && failed.detail.find("unknown command") != std::string::npos);
  ui.op_.Begin(operation::Kind::kWipe, "Data", now());
  ui.Print("Wiping Data...\n");
  assert(ui.op_.step() == "Wiping Data...");
}

int main(int argc, char** argv) {
  std::vector<std::string> traces, themes;
  bool quiet = false, after = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--quiet") quiet = true;
    else if (a == "--") after = true;
    else (after ? themes : traces).push_back(a);
  }
  if (traces.empty()) { fprintf(stderr, "usage: replay TRACE... -- THEME...\n"); return 2; }
  if (themes.empty()) themes.push_back("");  // state only, no rendering
  char tmpl[] = "/tmp/replay.XXXXXX";
  if (!mkdtemp(tmpl)) { perror("mkdtemp"); return 1; }
  const std::string dir = tmpl;
  CheckPrintOrigins(dir);
  Surface buf(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  long total_hits = 0, frames = 0, renders = 0;
  for (const auto& path : traces) {
    const auto events = LoadTrace(path);
    if (events.empty()) { fprintf(stderr, "%s: empty trace\n", path.c_str()); return 1; }
    const std::string name = path.substr(path.find_last_of('/') + 1);
    for (const auto& id : themes) {
      ReplayUI ui;
      ui.tmp_dir_ = dir;
      ui.sideload_path_ = dir + "/sideload.progress";
      unlink(ui.sideload_path_.c_str());
      unlink((dir + "/harness.progress").c_str());
      unlink((dir + "/adb.progress").c_str());
      ui.progressBarType = ScreenRecoveryUI::EMPTY, ui.progress = 0, ui.progressScopeStart = 0, ui.progressScopeSize = 0;
      ui.home.dashboard = false, ui.console_open_ = false;
      ui.console_log_ = "tests/custom/fakeroot/console.log";
      if (!id.empty()) {
        if (!LoadThemeHost(ui, "themes/" + id, id)) { fprintf(stderr, "%s: theme does not load\n", id.c_str()); return 1; }
        if (ui.RainOn()) FreezeRain(ui);
      }
      oscillation::Check check;
      fuse = FuseProvider();
      size_t next = 0;
      // A finished operation's result (install.cpp wrote Done/Failed) stays on the panel until a new
      // operation starts: a running look after it is a writer overwriting the result.
      double result_at = -1;
      std::string result_label;
      long replaced = 0;
      const double end = events.back().t;
      std::string drawn;
      for (frame = 0; now() <= end + 0.5; ++frame) {
        const double t = now();
        while (next < events.size() && events[next].t <= t) {
          const Event& e = events[next++];
          if (e.src == "side" && (e.cmd == "Done" || e.cmd == "Failed")) result_at = e.t;
          if ((e.src == "side" && e.cmd == "Clear") || (e.src == "ui" && e.cmd == "SetProgressType" && e.args != "EMPTY") ||
              (e.src == "fuse" && e.cmd == "start"))
            result_at = -1;
          Apply(ui, e);
        }
        ui.TimedAdvance();
        const auto a = ui.ComputeActivity();
        ++frames;
        if (result_at >= 0 && t > result_at + 0.2) {
          if (a.state == 2 || a.state == 3) result_label = a.label;
          else if (!result_label.empty() && !replaced++)
            fprintf(stderr, "RESULT LOST %s%s at %.2f s: \"%s\" replaced by \"%s\" (%s) with no new operation\n",
                    name.c_str(), id.empty() ? "" : (" [" + id + "]").c_str(), t, result_label.c_str(), a.label.c_str(),
                    a.detail.c_str());
        }
        using K = oscillation::Kind;
        const std::string el = oscillation::FeedActivity(check, a, t);
        check.Feed("page", ui.text_shown ? "log" : "install", t);
        if (a.show_percent) check.Feed(el + "percent", std::to_string(a.percent), t, K::kNumber);
        if (getenv("REPLAY_DEBUG") && id == themes[0]) {
          static std::string last;
          const std::string now_s = std::to_string(a.state) + " " + a.label + " | " + a.detail + " " +
                                    (a.show_percent ? std::to_string(a.percent) + "%" : "");
          if (now_s != last) printf("%8.3f %s\n", t, now_s.c_str()), last = now_s;
        }
        if (id.empty()) continue;
        // What the install page shows depends on these: render when one moves.
        const int percent = ui.progressBarType == ScreenRecoveryUI::DETERMINATE
                                ? std::clamp(static_cast<int>((ui.progressScopeStart + ui.progress * ui.progressScopeSize) * 100), 0, 100)
                                : -1;
        const std::string key = std::to_string(a.state) + a.label + "|" + std::to_string(percent) + "|" +
                                std::to_string(ui.progressBarType) + "|" + std::to_string(ui.current_icon_) + "|" +
                                ui.last_step_;
        if (key == drawn) continue;
        drawn = key;
        if (ctx) cairo_destroy(ctx);
        ctx = cairo_create(buf.get());
        gr_color(0, 0, 0, 255);
        cairo_paint(ctx);
        ui.anim_poll_at_ = 0;
        ui.DrawBackdrop();
        ui.page_name_ = "Install";
        ui.DrawPageHeader(false, false);
        ui.DrawInstallHero();
        ui.DrawActivity();
        ++renders;
        const theme::Rect act = ui.theme_.is_default() ? theme::Rect{ 40, kActivityTop, 1000, 2400 - kActivityTop - 40 } : ui.act_rect_;
        const theme::Rect hero{ ui.hero_cx_ - ui.hero_r_ - 60, ui.hero_cy_ - ui.hero_r_ - 60, 2 * ui.hero_r_ + 120, 2 * ui.hero_r_ + 120 };
        check.Feed(el + "colour", Colours(buf.get(), act), t);
        check.Feed("hero[" + oscillation::Family(a) + "].colour", Colours(buf.get(), hero), t);
      }
      const std::string where = name + (id.empty() ? "" : " [" + id + "]");
      const size_t n = (quiet ? check.hits().size() : check.Report(where)) + (replaced ? 1 : 0);
      if (n && quiet) printf("HITS %s %zu\n", where.c_str(), n);
      total_hits += n;
    }
  }
  unlink((dir + "/sideload.progress").c_str());
  unlink((dir + "/harness.progress").c_str());
  unlink((dir + "/adb.progress").c_str());
  rmdir(dir.c_str());
  if (ctx) cairo_destroy(ctx);
  printf("replay: %zu traces x %zu themes, %ld frames, %ld renders, %ld oscillations\n", traces.size(), themes.size(),
         frames, renders, total_hits);
  return total_hits ? 1 : 0;
}
