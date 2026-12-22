// Page switches present only the old page or the new page: no frame of the bare
// text/log page, no empty frame. The model replays the redraw calls the phone
// makes between two pages (recovery.cpp PromptAndWait loop, sub pages, install
// picker, settings, theme picker, console) through the same page_hold.h the
// ScreenRecoveryUI uses, with the progress thread's 24 fps ticks in every gap.
// Run with the hold off it must count bad frames (the stock behaviour), with
// the hold on none.
#include <cassert>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
#include "../../recovery_ui/page_hold.h"

struct Menu { std::string page; int selection; };

struct Ui {
  explicit Ui(bool h) : hold_on(h) {}
  bool hold_on;
  bool show_text = true, console = false;
  std::unique_ptr<Menu> menu_;
  page_hold::PageHold<Menu> page_hold_;
  std::vector<std::string> frames;

  // draw_screen_locked + flip: what the panel shows.
  void update() {
    page_hold::PageHold<Menu>::Draw hold(page_hold_, &menu_);
    if (!show_text) frames.push_back("graphics");
    else if (console) frames.push_back("console");
    else frames.push_back(menu_ ? menu_->page : "TEXT");
  }
  void tick(int n = 2) { while (n--) update(); }  // progress thread between calls
  bool busy = false;  // an operation runs; its page is the log page with progress
  void SetBackground(bool op = false) { if (hold_on && op) page_hold_.Release(); busy = op; update(); }
  void SetProgressType(bool op = false) { if (hold_on && op) page_hold_.Release(); busy = op; update(); }
  void Operation() { SetBackground(true); SetProgressType(true); Print(); Print(); tick(); }
  void Print() { update(); tick(1); }
  void ShowText(bool v) { if (hold_on && show_text != v) page_hold_.Release(); show_text = v; update(); }
  int ShowMenu(const std::string& page, bool menu_only, int chosen, int initial = 0) {
    std::vector<std::string> items{ "a", "b", "c", "d" };
    const std::string sig = menu_only ? "" : page_hold::Signature({ page }, items);
    if (hold_on && !menu_only && initial == 0) initial = page_hold_.Recall(sig, 0);
    page_hold_.Release();
    menu_ = std::make_unique<Menu>(Menu{ page, initial });
    update();
    tick();
    if (hold_on) page_hold_.Leave(&menu_);
    else menu_.reset();
    if (hold_on && !menu_only) {
      if (chosen >= 0) page_hold_.Remember(sig, chosen);
      else page_hold_.Forget(sig);
    }
    tick();
    return initial;
  }
  void Console() { console = true; update(); tick(); console = false; update(); }
};

// Every frame after |from| was first shown must be |from| or |to|.
int Bad(const std::vector<std::string>& f, size_t start, const std::string& from, const std::string& to,
        const std::string& via) {
  int bad = 0;
  bool seen_to = false;  // the old page must not come back once the new one showed
  for (size_t i = start; i < f.size(); ++i)
    if ((f[i] != from && f[i] != to && f[i] != via) || (f[i] == from && seen_to && from != to)) {
      ++bad;
    } else if (f[i] == to) {
      seen_to = true;
    }
  if (f.size() > start && f.back() != to) ++bad;  // the switch must arrive
  return bad;
}

struct Step { std::string name; std::function<void(Ui&)> run; std::string from, to, via = "-"; };

int Run(bool hold_on, bool verbose) {
  // The loop top of PromptAndWait runs before every home menu.
  auto loop_top = [](Ui& u) { u.SetBackground(); u.SetProgressType(); };
  std::vector<Step> steps = {
    { "home -> wipe page", [&](Ui& u) { u.ShowMenu("wipe", true, -5); }, "home", "wipe" },
    { "wipe -> back home", [&](Ui& u) { loop_top(u); u.ShowMenu("home", false, 1); }, "wipe", "home" },
    { "home -> advanced -> nested", [&](Ui& u) { u.ShowMenu("advanced", false, 2); }, "home", "advanced" },
    { "advanced -> nested mount", [&](Ui& u) { u.Print(); u.ShowMenu("mount", true, -5); }, "advanced", "mount" },
    { "mount -> back advanced", [&](Ui& u) { u.ShowMenu("advanced", false, -5); }, "mount", "advanced" },
    { "advanced -> back home", [&](Ui& u) { loop_top(u); u.ShowMenu("home", false, 0); }, "advanced", "home" },
    { "home -> install picker", [&](Ui& u) { u.ShowMenu("install", true, -5); }, "home", "install" },
    { "install picker -> back", [&](Ui& u) { loop_top(u); u.ShowMenu("home", false, 3); }, "install", "home" },
    { "home -> settings", [&](Ui& u) { u.ShowMenu("settings", true, 2); }, "home", "settings" },
    { "settings row toggles", [&](Ui& u) { u.Print(); u.ShowMenu("settings", true, -5, 2); }, "settings", "settings" },
    { "settings -> theme picker", [&](Ui& u) { u.ShowText(true); u.ShowMenu("theme", true, 0); }, "settings", "theme" },
    { "theme picker -> settings", [&](Ui& u) { u.ShowMenu("settings", true, -5); }, "theme", "settings" },
    { "settings -> home", [&](Ui& u) { loop_top(u); u.ShowMenu("home", false, 0); }, "settings", "home" },
    // A confirmed wipe: the confirmation must go when the operation starts
    // (never stay up with Yes lit), then its progress page, then home.
    { "home -> confirm", [&](Ui& u) { u.ShowMenu("confirm", true, 1); }, "home", "confirm" },
    { "confirm Yes -> wipe runs", [&](Ui& u) { u.Operation(); }, "confirm", "TEXT" },
    { "wipe done -> home", [&](Ui& u) { u.busy = false; loop_top(u); u.ShowMenu("home", false, 0); }, "TEXT", "home" },
    { "console open", [&](Ui& u) { u.console = true; u.update(); u.tick(); }, "home", "console" },
    { "console close", [&](Ui& u) { u.console = false; u.update(); u.tick(); }, "console", "home" },
  };
  Ui u(hold_on);
  u.ShowMenu("home", false, 4);
  int total = 0;
  for (auto& s : steps) {
    const size_t start = u.frames.size();
    s.run(u);
    const int bad = Bad(u.frames, start, s.from, s.to, s.via);
    if (verbose && bad) fprintf(stderr, "  %s: %d bad frames\n", s.name.c_str(), bad);
    total += bad;
  }
  return total;
}

int main() {
  const int before = Run(false, false), after = Run(true, true);
  printf("page switch frames: stock %d bad, held %d bad\n", before, after);
  assert(before > 0);  // the check sees the stock popping
  assert(after == 0);

  // Going back lands on the row the user left; confirmations start at the top.
  Ui u(true);
  u.ShowMenu("home", false, 3);
  assert(u.ShowMenu("home", false, -5) == 3);
  assert(u.ShowMenu("home", false, -5) == 0);  // Back forgets the row
  u.ShowMenu("confirm", true, 1);
  assert(u.ShowMenu("confirm", true, -5) == 0);
  return 0;
}
