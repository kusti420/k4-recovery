#pragma once
// The console over the install page (owner, 2026-12-19: "Console" did nothing
// mid-install). The install runs on the main thread, which is the only reader
// of the input queue (ShowConsole's loop, the menu): a tap on the hero's
// Console button sat in the queue until the install was over. The install page
// therefore handles its own controls on the input thread, decided here.
#include <linux/input-event-codes.h>

namespace install_console {

// What an install shows (owner, 2026-12-19): the live console, opened by the
// install itself on every path (command file with or without the unlock
// prompt, sideload, install from storage), in every theme. The Console button
// switches to the LOG page and back while it runs; the back arrow goes home
// only once the install is over. The styled progress hero is gone: a
// successful install turned the text off just before the reboot (so that it
// reboots, command_unlock::ShowMenuAfter), and the page jumped LOG -> hero for
// its last seconds, the end-of-install flash on the daily.
enum class View { kHero, kConsole, kText };
inline View Shown(bool show_text, bool console_open, bool styled) {
  if (console_open && styled) return View::kConsole;
  return show_text || styled ? View::kText : View::kHero;
}

// A menu takes both the screen and input together. EndOperation alone
// keeps the result visible through an automatic reboot. ShowConsole owns
// its own reader and is independent of the install overlay.
inline bool EnterMenu(bool& console_open, bool& console_from_install) {
  if (!console_from_install) return false;
  console_open = console_from_install = false;
  return true;
}

// The input thread handles the install overlay until it closes or a menu
// takes over. A menu or ShowConsole loop reads its own queued input.
inline bool InputThreadHandles(bool styled, bool menu_shown, bool other_page, bool reader_waiting,
                               bool console_open, bool console_from_install) {
  if (!styled || other_page) return false;
  if (console_open) return console_from_install;
  return !menu_shown && !reader_waiting;
}

struct Input {
  bool touch = false;
  bool on_button = false;  // the Console button of this theme
  bool on_back = false;    // the back arrow (console only)
  bool on_pill = false;    // the "jump to newest" pill (console only)
  bool upper = false;      // a tap in the upper half of the page area
  bool in_page = false;    // a tap inside the page area
  int key = 0;
  bool volup_held = false;
};
enum class Act { kPass, kSwallow, kOpen, kClose, kScroll, kJump };

// |page| rows per page step. *delta: rows to scroll (positive: back in time).
// |installing|: the install still runs (nobody reads the queue): the back
// arrow, back and power do not leave the console then; the Console button does.
inline Act Decide(bool console_open, bool installing, const Input& in, int page, int* delta) {
  *delta = 0;
  if (!console_open) {
    if (in.touch) return in.on_button ? Act::kOpen : Act::kPass;  // the LOG page during an install
    return in.key == KEY_POWER && in.volup_held ? Act::kOpen : Act::kPass;
  }
  if (in.touch) {
    if (in.on_button) return Act::kClose;
    if (in.on_back) return installing ? Act::kSwallow : Act::kClose;
    if (in.on_pill) return Act::kJump;
    if (!in.in_page) return Act::kSwallow;
    *delta = in.upper ? page : -page;
    return Act::kScroll;
  }
  switch (in.key) {
    case KEY_POWER: case KEY_ENTER: case KEY_BACK: case KEY_ESC: return installing ? Act::kSwallow : Act::kClose;
    case KEY_UP: case KEY_VOLUMEUP: *delta = 4; return Act::kScroll;
    case KEY_DOWN: case KEY_VOLUMEDOWN: *delta = -4; return Act::kScroll;
  }
  return Act::kSwallow;
}

}  // namespace install_console
