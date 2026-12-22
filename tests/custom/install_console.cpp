// Installs show the LOG page on every path, and the Console button works while
// the installer runs (owner, 2026-12-19). Before: a styled install drew the
// progress hero while show_text was off (command file without a prompt), and
// the LOG page after the unlock prompt; a successful install then turned the
// text off so it would reboot, and the page jumped LOG -> hero for its last
// seconds (the end-of-install flash). A tap on Console sat in the input queue:
// the main thread, its only reader, was busy installing.
#include "../../recovery_ui/include/recovery_ui/install_console.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace install_console;

int main() {
  // Every path, every moment of an install: the LOG page. The success
  // ShowText(false) before the reboot changes nothing on a styled page.
  for (bool text : { true, false }) assert(Shown(text, false, true) == View::kText);
  if (Shown(true, false, true) != Shown(false, false, true)) {
    fprintf(stderr, "FAIL end of install: the page switches when the text goes off\n");
    return 1;
  }
  assert(Shown(false, false, false) == View::kHero);  // the stock unthemed picture page stays stock

  // Nobody reads the queue during the install: the input thread handles the console.
  assert(InputThreadHandles(true, false, false, false, false, false));
  assert(!InputThreadHandles(true, false, false, true, false, false));  // a menu loop waits: its own handling
  assert(!InputThreadHandles(true, true, false, false, false, false));  // a menu is up
  assert(!InputThreadHandles(true, false, true, false, false, false));  // picker, credential, dashboard
  assert(!InputThreadHandles(true, false, false, false, true, false));  // ShowConsole's own console
  assert(InputThreadHandles(true, false, false, false, true, true));     // the install's console, installing
  assert(InputThreadHandles(true, true, false, true, true, true));       // overlay still owns input until handoff

  // Automatic reboot has no menu. The result remains on screen until
  // ShowMenu presents a dashboard or a prompt (including blocked reboot).
  for (bool dashboard : { false, true }) {
    bool visible = true, owned = true;
    assert(Shown(false, visible, true) == View::kConsole);
    assert(EnterMenu(visible, owned));
    assert(!visible && !owned);
    assert(Shown(true, visible, true) == View::kText);
    for (bool waiting : { false, true })
      assert(!InputThreadHandles(true, true, dashboard, waiting, visible, owned));
    assert(!EnterMenu(visible, owned));
    visible = true;  // explicit ShowConsole, not an installer overlay
    assert(!EnterMenu(visible, owned) && visible);
  }

  int d = 0;
  Input tap_button; tap_button.touch = true; tap_button.on_button = true;
  Input tap_else; tap_else.touch = true; tap_else.in_page = true; tap_else.upper = true;
  Input tap_back; tap_back.touch = true; tap_back.on_back = true;
  Input power; power.key = KEY_POWER;
  Input power_up = power; power_up.volup_held = true;
  Input vol_up; vol_up.key = KEY_VOLUMEUP;
  assert(Decide(false, true, tap_button, 10, &d) == Act::kOpen);
  assert(Decide(false, true, tap_else, 10, &d) == Act::kPass);
  assert(Decide(false, true, power_up, 10, &d) == Act::kOpen);
  assert(Decide(false, true, power, 10, &d) == Act::kPass);
  assert(Decide(true, true, tap_button, 10, &d) == Act::kClose);
  assert(Decide(true, true, tap_back, 10, &d) == Act::kSwallow);   // installing: stays
  assert(Decide(true, true, power, 10, &d) == Act::kSwallow);
  assert(Decide(true, false, tap_back, 10, &d) == Act::kClose);     // install over: home
  assert(Decide(true, false, power, 10, &d) == Act::kClose);
  assert(Decide(true, true, vol_up, 10, &d) == Act::kScroll && d == 4);
  assert(Decide(true, true, tap_else, 10, &d) == Act::kScroll && d == 10);

  // An install starts on the console (SetBackground(INSTALLING_UPDATE) opens
  // it); the Console button goes to the LOG page and back, back waits for the end.
  bool open = true;
  auto step = [&](const Input& in) {
    const auto a = Decide(open, true, in, 10, &d);
    if (a == Act::kOpen) open = true;
    if (a == Act::kClose) open = false;
    return Shown(true, open, true);
  };
  assert(Shown(true, open, true) == View::kConsole && Shown(false, open, true) == View::kConsole);
  assert(step(vol_up) == View::kConsole);
  assert(step(tap_back) == View::kConsole);
  assert(step(tap_button) == View::kText);
  assert(step(tap_button) == View::kConsole);
  assert(Decide(open, false, tap_back, 10, &d) == Act::kClose);
  // The locked path (the daily, owner 2026-12-19 "more flickering in the end"):
  // the unlock prompt turns the text on, the install runs on the console, and
  // on success recovery.cpp turns the text off so that it reboots
  // (command_unlock::ShowMenuAfter). 52de877b drew the progress hero for text
  // off: the page jumped LOG -> hero for the last seconds. Now nothing changes
  // on screen from the install's start to the reboot, console open or not.
  for (bool user_closed : { false, true }) {
    bool show_text = true;                 // the prompt page left the text on
    bool console = true;                   // BeginOperation(kInstall) opened it
    if (user_closed) console = false;      // the Console button: LOG page
    const View during = Shown(show_text, console, true);
    show_text = false;                     // success: ShowText(false) before the reboot
    const View end = Shown(show_text, console, true);
    if (during != end || end == View::kHero) {
      fprintf(stderr, "FAIL locked path, success: the page changes before the reboot (%d -> %d)\n",
              static_cast<int>(during), static_cast<int>(end));
      return 1;
    }
  }
  printf("install page: console on every path, no switch at the end, console opens and closes mid-install\n");
  return 0;
}
