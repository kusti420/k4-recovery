#pragma once
// Key-only navigation on a phone with volume up/down and power but no Back
// key (the A52s): holding power is Back on every page. Pure, for host tests.
#include <linux/input.h>

namespace key_nav {

// The key to queue for a registered key, or -1 to keep the default handling.
inline int LongPressKey(int key, bool long_press, bool text_visible) {
  if (long_press && text_visible && key == KEY_POWER) return KEY_BACK;
  return -1;
}

// Sub pages (not the home grid) show the key hint above the Activity panel.
inline bool ShowKeyHint(bool styled, bool is_main) { return styled && !is_main; }

}  // namespace key_nav
