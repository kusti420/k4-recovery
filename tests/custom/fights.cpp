// No two layers fight for the screen (owner, 2026-12-19: Brutalist's bottom
// panel flickered, "two things overwriting one another trying to be on top").
// The phone has two buffers; between full redraws the progress thread paints
// only the live layers (DrawAnimationFrame: Activity dot/bar/pulse, ring,
// cursor, fish) on the buffer it flips next, which holds the frame of two flips
// ago. Rule: every flipped frame equals the full frame of the same instant.
// A live patch that covers ink the full frame draws on top of it (text, a
// button, a rule), a live part left over from an older state, or a live layer
// on a page that has none, shows as a pixel that differs; the box and theme are
// reported. Every theme x page x Activity state, at several phases, on a base
// two flips stale, with the poll on (as the phone runs it every live frame).
#include <cstdio>
#include <functional>
#include "theme_host.h"

static Surface bufs[2];
static std::vector<unsigned char> Snap(int i) {
  cairo_surface_flush(bufs[i].get());
  auto d = cairo_image_surface_get_data(bufs[i].get());
  return std::vector<unsigned char>(d, d + cairo_image_surface_get_stride(bufs[i].get()) * 2400);
}
static void Use(int i) {
  if (ctx) cairo_destroy(ctx);
  ctx = cairo_create(bufs[i].get());
}

static void SubPage(ScreenRecoveryUI& ui) {
  const std::vector<std::string> headers{ "Advanced" };
  const std::vector<std::string> items{ "Reboot to bootloader", "Mount /system", "View recovery logs" };
  ui.page_name_ = ScreenRecoveryUI::PageNameOf(headers);
  ui.page_items_ = items;
  ui.DrawBackdrop();
  ui.DrawPageHeader(true, false);
  int y = 420;
  if (!ui.theme_.is_default()) y += ui.DrawPageHeadings(64, y, headers);
  else y += 96;
  for (size_t i = 0; i < items.size(); ++i) {
    if (ui.theme_.is_default()) ui.DrawCard(112, y, 856, 144, 0);
    else ui.DrawRowThemed(112, y, 856, 144, 0);
    ui.DrawMenuRow(112, y, 856, 144, items[i], i == 0);
    y += 152;
  }
  ui.DrawActivity();
}

int main(int argc, char** argv) {
  for (auto& b : bufs) b.reset(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  custom_settings::Current().joel = true;
  long hits = 0, checked = 0;
  // A private directory for the adb push progress file: other tests and other
  // checkouts running at the same time read and write the host's /tmp.
  char tmpl[] = "/tmp/fights.XXXXXX";
  if (!mkdtemp(tmpl)) { perror("mkdtemp"); return 1; }
  const std::string push_dir = tmpl, push_file = push_dir + "/adb.progress";
  for (int a = 1; a < argc; ++a) {
    const std::string id = argv[a];
    ScreenRecoveryUI ui;
    ui.tmp_dir_ = push_dir;
    if (!LoadThemeHost(ui, "themes/" + id, id)) { fprintf(stderr, "%s: theme does not load\n", id.c_str()); return 1; }
    // A pulse can leave any segment of the arc lit in the older buffer.
    // Test the union of those positions by clearing a fully lit track.
    if (ui.theme_.ring_arc) {
      auto r = ui.theme_.activity_rect;
      ui.ring_ = {r.x + r.w / 2, r.y + r.h / 2, std::min(r.w, r.h) / 2 - 24};
      ui.act_home_ = true;
      ui.activity_.state = 1;
      for (int i = 0; i < 2; ++i) {
        Use(i);
        ui.DrawBackdropThemed(true);
        if (i) {
          ui.activity_.percent = 100;
          ui.DrawRingLive();
        }
        ui.activity_.percent = 0;
        ui.DrawRingLive();
      }
      const auto clean = Snap(0), cleared = Snap(1);
      int stale = 0;
      for (size_t j = 0; j < clean.size(); j += 4)
        stale += memcmp(&clean[j], &cleared[j], 3) != 0;
      printf("%s arc: %d stale pixels\n", id.c_str(), stale);
      if (stale) ++hits;
      ui.activity_ = {};
    }
    // A rain step is always a full frame on both buffers; live frames run
    // between steps and while the rain is paused: hold it there, and require
    // that live frames over the rain were compared.
    const bool rain = ui.RainOn();
    if (rain) FreezeRain(ui);
    const long checked0 = checked;
    ui.console_log_ = "tests/custom/fakeroot/console.log";
    struct Page { const char* name; bool install; std::function<void()> draw; };
    const Page pages[] = {
      { "home", false, [&] { ui.home.dashboard = true; ui.console_open_ = false; ui.DrawDashboard(); } },
      { "advanced", false, [&] { ui.home.dashboard = false; ui.console_open_ = false; SubPage(ui); } },
      { "legacy-hero", true, [&] { ui.home.dashboard = false; ui.console_open_ = false; ui.DrawBackdrop(); ui.page_name_ = "Install";
                               ui.DrawPageHeader(false, false); ui.DrawInstallHero(); ui.DrawActivity(); } },
      { "unlock", false, [&] { ui.home.dashboard = false; ui.console_open_ = false; ui.cred_open_ = true; ui.cred_title_ = "Unlock data";
                               ui.cred_msg_ = "Enter the screen lock PIN"; ui.DrawCredential(); } },
      { "console", false, [&] { ui.home.dashboard = false; ui.console_open_ = true; ui.console_read_at_ = 0; ui.DrawBackdrop();
                                ui.page_name_ = "Console"; ui.DrawPageHeader(true, false); ui.DrawConsoleCard(); ui.DrawActivity(); ui.DrawConsole(); } },
      { "installer", false, [&] { ui.home.dashboard = false; ui.console_open_ = true; ui.console_read_at_ = 0; ui.DrawBackdrop();
                                ui.page_name_ = "Console"; ui.DrawPageHeader(true, false); ui.DrawConsoleCard(); ui.DrawActivity(); ui.DrawConsole(); } },
    };
    // push: a line for /tmp/adb.progress (an adb push running or just done).
    struct State { int bar; float p; const char* step; const char* push; bool advance = false; };
    const State states[] = { { ScreenRecoveryUI::EMPTY, 0, "", nullptr },
                             { ScreenRecoveryUI::INDETERMINATE, 0, "Waiting for sideload", nullptr },
                             { ScreenRecoveryUI::DETERMINATE, .42f, "Installing system", nullptr },
                             { ScreenRecoveryUI::DETERMINATE, 1, "Installing system", nullptr },
                             { ScreenRecoveryUI::EMPTY, 0, "push running", "50 1048576 2097152 Running a.bin" },
                             { ScreenRecoveryUI::EMPTY, 0, "push advancing", "50 1048576 2097152 Running a.bin", true },
                             { ScreenRecoveryUI::EMPTY, 0, "push done", "100 2097152 2097152 Done a.bin" } };
    for (const auto& pg : pages)
      for (const auto& st : states) {
        ui.cred_open_ = std::string(pg.name) == "unlock";
        ui.install_console_ = std::string(pg.name) == "installer";
        ui.installer_out_ = { "One UI 9", "a52sxq" };
        ++ui.installer_gen_;
        ui.progressBarType = st.bar, ui.progress = st.p, ui.last_step_ = st.step;
        ui.op_ = {};
        if (st.bar != ScreenRecoveryUI::EMPTY) ui.op_.Begin(operation::Kind::kInstall, "rom.zip", 0), ui.op_.Progress(static_cast<int>(st.p * 100)), ui.op_.Step(st.step);
        ui.current_icon_ = ScreenRecoveryUI::EMPTY;
        ui.arbiter_ = {};
        unlink(push_file.c_str());
        if (st.push) {
          FILE* f = fopen(push_file.c_str(), "w");
          fprintf(f, "%ld %s\n", static_cast<long>(wall_now()), st.push);
          fclose(f);
        }
        // Flip sequence as ProgressThreadLoop runs it: full on buffer 0, the
        // owed full on buffer 1, then live frames alternating 0, 1, 0, ...
        frame = 100;
        const long minute0 = wall_now() / 60;
        Use(0); gr_color(0, 0, 0, 255); cairo_paint(ctx); pg.draw();
        ++frame;
        // A transfer can advance between the two full draws, before live
        // animation resumes on the older buffer.
        if (st.advance) {
          FILE* f = fopen(push_file.c_str(), "w");
          if (!f) return 1;
          fprintf(f, "%ld 75 1572864 2097152 Running a.bin\n", static_cast<long>(wall_now()));
          fclose(f);
        }
        ui.full_pending_ = 1;
        Use(1); gr_color(0, 0, 0, 255); cairo_paint(ctx);
        ui.DrawOwedFrame(pg.draw);
        if (getenv("FIGHTS_DEBUG")) printf("%s %s %s: panel \"%s\" state %d\n", id.c_str(), pg.name, st.step, ui.activity_.label.c_str(), ui.activity_.state);
        const long before = checked;
        for (int k = 0; k < 8; ++k) {
          ++frame;
          const int b = k % 2;
          Use(b);
          ui.anim_poll_at_ = 0;
          const long minute = wall_now() / 60;
          if (ui.full_pending_) {
            gr_color(0, 0, 0, 255); cairo_paint(ctx);
            ui.DrawOwedFrame(pg.draw);
            continue;
          }
          // Row-only scroll restores leave the header and panel untouched.
          const bool cached = ui.console_open_ && !rain && k == 4;
          if (cached) ui.RefreshConsoleLive();
          const bool live = cached || ui.DrawAnimationFrame(pg.install);
          if (!live) {  // the phone redraws the whole frame here: nothing to compare
            gr_color(0, 0, 0, 255); cairo_paint(ctx); pg.draw();
            continue;
          }
          const auto shown = Snap(b);
          // Reference: the full frame at the same instant, on the other buffer
          // (restored afterwards: it is the next base).
          const auto keep = Snap(1 - b);
          Use(1 - b); gr_color(0, 0, 0, 255); cairo_paint(ctx); pg.draw();
          const auto ref = Snap(1 - b);
          {
            cairo_surface_flush(bufs[1 - b].get());
            memcpy(cairo_image_surface_get_data(bufs[1 - b].get()), keep.data(), keep.size());
            cairo_surface_mark_dirty(bufs[1 - b].get());
          }
          if (wall_now() / 60 != minute || minute != minute0) continue;  // the phone redraws all on a new minute
          ++checked;
          const int stride = cairo_image_surface_get_stride(bufs[0].get());
          int x0 = 1080, y0 = 2400, x1 = -1, y1 = -1;
          long n = 0;
          for (int y = 0; y < 2400; ++y)
            for (int x = 0; x < 1080; ++x) {
              const auto at = y * stride + x * 4;
              // A one-level change can accumulate as a translucent edge
              // blends over the same buffer on successive live passes.
              if (memcmp(&shown[at], &ref[at], 3) == 0) continue;
              ++n;
              x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
            }
          if (n > 0) {
            ++hits;
            fprintf(stderr, "FIGHT %s %s [%s %d%%] live frame %d differs from the full frame: %ld px in %d,%d-%d,%d\n",
                    id.c_str(), pg.name, st.step, int(st.p * 100), k, n, x0, y0, x1, y1);
            if (const char* out = getenv("FIGHTS_OUT")) {
              const std::string base = std::string(out) + "/" + id + "-" + pg.name + "-" + std::to_string(int(st.p * 100)) + "-" + std::to_string(st.bar);
              cairo_surface_write_to_png(bufs[b].get(), (base + "-live.png").c_str());
              Use(1 - b); gr_color(0, 0, 0, 255); cairo_paint(ctx); pg.draw();
              cairo_surface_write_to_png(bufs[1 - b].get(), (base + "-full.png").c_str());
            }
            break;
          }
        }
        if (checked == before && wall_now() / 60 == minute0) {
          fprintf(stderr, "%s %s [%s]: no frames compared\n", id.c_str(), pg.name, st.step);
          return 1;
        }
      }
    if (rain && checked == checked0) { fprintf(stderr, "%s: no live frame over the rain was compared\n", id.c_str()); return 1; }
  }
  unlink(push_file.c_str());
  rmdir(push_dir.c_str());
  if (ctx) cairo_destroy(ctx);
  printf("fights: %ld live frames compared, %ld fights\n", checked, hits);
  return hits ? 1 : 0;
}
