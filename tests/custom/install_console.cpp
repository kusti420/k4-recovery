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
  assert(InputThreadHandles(true, false, false, false, true, true));     // ours: close it again

  int d = 0;
  Input tap_button; tap_button.touch = true; tap_button.on_button = true;
  Input tap_else; tap_else.touch = true; tap_else.in_page = true; tap_else.upper = true;
  Input tap_back; tap_back.touch = true; tap_back.on_back = true;
  Input power; power.key = KEY_POWER;
  Input power_up = power; power_up.volup_held = true;
  Input vol_up; vol_up.key = KEY_VOLUMEUP;
  assert(Decide(false, tap_button, 10, &d) == Act::kOpen);
  assert(Decide(false, tap_else, 10, &d) == Act::kPass);
  assert(Decide(false, power_up, 10, &d) == Act::kOpen);
  assert(Decide(false, power, 10, &d) == Act::kPass);
  assert(Decide(true, tap_button, 10, &d) == Act::kClose);
  assert(Decide(true, tap_back, 10, &d) == Act::kClose);
  assert(Decide(true, power, 10, &d) == Act::kClose);
  assert(Decide(true, vol_up, 10, &d) == Act::kScroll && d == 4);
  assert(Decide(true, tap_else, 10, &d) == Act::kScroll && d == 10);

  // Open, wait, close during an install: LOG -> console -> LOG.
  bool open = false;
  auto step = [&](const Input& in) {
    const auto a = Decide(open, in, 10, &d);
    if (a == Act::kOpen) open = true;
    if (a == Act::kClose) open = false;
    return Shown(true, open, true);
  };
  assert(step(tap_button) == View::kConsole);
  assert(step(vol_up) == View::kConsole);
  assert(step(tap_back) == View::kText);
  assert(step(power_up) == View::kConsole);
  assert(step(power) == View::kText);
  printf("install page: LOG on every path, no switch at the end, console opens and closes mid-install\n");
  return 0;
}
