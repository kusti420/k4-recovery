#pragma once
// The console over the install page (owner, 2026-12-19: "Console" did nothing
// mid-install). The install runs on the main thread, which is the only reader
// of the input queue (ShowConsole's loop, the menu): a tap on the hero's
// Console button sat in the queue until the install was over. The install page
// therefore handles its own controls on the input thread, decided here.
#include <linux/input-event-codes.h>

namespace install_console {

// What the page shows (owner, 2026-12-19): every install shows the LOG page
// with the installer text, on every path; the Activity bar carries the percent
// and the step. The stock picture page is left only for the unthemed stock UI.
// show_text going off at the end of a successful install (so that it reboots,
// command_unlock::ShowMenuAfter) changes nothing on screen: a styled page that
// switched to the progress hero there for its last seconds was the
// end-of-install flash on the daily.
enum class View { kHero, kConsole, kText };
inline View Shown(bool show_text, bool console_open, bool styled) {
  if (console_open && styled) return View::kConsole;
  return show_text || styled ? View::kText : View::kHero;
}

// Who handles a tap on the Console button: the queue reader (a menu or
// ShowConsole loop) when one waits; nobody reads the queue while the main
// thread installs, so then the input thread opens and closes the console.
inline bool InputThreadHandles(bool styled, bool menu_shown, bool other_page, bool reader_waiting,
                               bool console_open, bool console_from_install) {
  if (!styled || menu_shown || other_page || reader_waiting) return false;
  return !console_open || console_from_install;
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
inline Act Decide(bool console_open, const Input& in, int page, int* delta) {
  *delta = 0;
  if (!console_open) {
    if (in.touch) return in.on_button ? Act::kOpen : Act::kPass;
    return in.key == KEY_POWER && in.volup_held ? Act::kOpen : Act::kPass;
  }
  if (in.touch) {
    if (in.on_button || in.on_back) return Act::kClose;
    if (in.on_pill) return Act::kJump;
    if (!in.in_page) return Act::kSwallow;
    *delta = in.upper ? page : -page;
    return Act::kScroll;
  }
  switch (in.key) {
    case KEY_POWER: case KEY_ENTER: case KEY_BACK: case KEY_ESC: return Act::kClose;
    case KEY_UP: case KEY_VOLUMEUP: *delta = 4; return Act::kScroll;
    case KEY_DOWN: case KEY_VOLUMEDOWN: *delta = -4; return Act::kScroll;
  }
  return Act::kSwallow;
}

}  // namespace install_console
