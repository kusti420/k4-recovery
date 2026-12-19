// Key-only navigation: holding power is Back (the A52s has no Back key), a
// short press still selects, and the real code paths use the rule.
#include <cassert>
#include <fstream>
#include <sstream>
#include <string>
#include "recovery_ui/key_nav.h"
#include "recovery_ui/ui_strings.h"

static std::string Slurp(const char* path) {
  std::ifstream f(path);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

int main() {
  using key_nav::LongPressKey;
  assert(LongPressKey(KEY_POWER, true, true) == KEY_BACK);
  assert(LongPressKey(KEY_POWER, false, true) == -1);   // a short press selects
  assert(LongPressKey(KEY_POWER, true, false) == -1);   // hidden text: no menu to leave
  assert(LongPressKey(KEY_VOLUMEUP, true, true) == -1);
  assert(key_nav::ShowKeyHint(true, false) && !key_nav::ShowKeyHint(true, true));
  // The hint names the Back gesture and fits one line of the log font (51 columns).
  const std::string hint = ui_strings::kKeyHint;
  assert(hint.find("Hold power: back") != std::string::npos && hint.size() <= 51);

  // CheckKey maps the long press before anything else enqueues the key.
  const std::string ui = Slurp("recovery_ui/ui.cpp");
  const size_t check = ui.find("RecoveryUI::KeyAction RecoveryUI::CheckKey(");
  const size_t mapped = ui.find("key_nav::LongPressKey(key, is_long_press", check);
  const size_t power7 = ui.find("Press power seven times", check);
  assert(check != std::string::npos && mapped != std::string::npos && mapped < power7);
  // Every list draws the hint; the theme picker leaves on KEY_BACK.
  const std::string screen = Slurp("recovery_ui/screen_ui.cpp");
  assert(screen.find("ui_strings::kKeyHint") != std::string::npos);
  const size_t picker = screen.find("void ScreenRecoveryUI::ShowThemePicker()");
  assert(screen.find("KEY_BACK", picker) < screen.find("\n}\n", picker));
  return 0;
}
