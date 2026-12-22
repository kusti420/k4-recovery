"""Exercise the display entry points with a locale preview on the front buffer."""
import pathlib
import subprocess
import tempfile

import sys

tree = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ".")
src = (tree / "recovery_ui/screen_ui.cpp").read_text()


def body(name):
    return src.split("void ScreenRecoveryUI::" + name + "(", 1)[1].split("{", 1)[1].split("\n}", 1)[0]


def prefix(name, until):
    code, sep, _ = body(name).partition(until)
    assert sep, until
    return code


# The preview entry and exit, plus the code before each competing writer.
# Replace the expensive paint with a counter. One progress tick must never
# reach the page's animation, even if an old frame is owed.
preview = body("SelectAndShowBackgroundText").rsplit("lg(updateMutex);", 1)[1].split("gr_color", 1)[0]
leave = body("CheckBackgroundTextImages").split("SetLocale(saved_locale);", 1)[1]
tick = prefix("ProgressThreadLoop", "page_hold::PageHold").split("lg(updateMutex);", 1)[1]
code = r"""
#include <cstdio>
#include <string>
struct UI {
  bool locale_preview_ = false, pagesIdentical = true;
  int full_pending_ = 0, flips = 0;
  std::string console_bg_key_ = "previous";
  struct { void unlock() {} } lg;
  void usleep(int) {}
  bool FishOn() { return true; }
  struct { int state = 0; } activity_;
  double animation_fps_ = 24;
  void enter() { %s }
  void update_screen_locked() { %s ++flips; full_pending_ = 1; }
  void progress() { %s ++flips; }
  void animation() { [[maybe_unused]] double interval;
    do { %s ++flips; } while(false); }
  void leave() { %s }
};
int main() {
  UI ui;
  ui.enter();
  ui.animation();
  ui.update_screen_locked();
  ui.progress();
  int conflicts = ui.flips;
  ui.leave();
  int restored = ui.flips - conflicts;
  ui.animation();
  printf("locale preview: %%d competing paints from 3 shared writers, %%d exit paints\n",
         conflicts, restored);
  if (conflicts) return 1;
  return restored != 1 || ui.full_pending_ != 1 || !ui.console_bg_key_.empty() ||
         ui.flips != 2 || ui.locale_preview_;
}
""" % (preview, prefix("update_screen_locked", "draw_screen_locked();"),
       prefix("update_progress_locked", "FeedOperationProgress();"), tick, leave)

# A new direct flip or a new caller bypassing the gates needs its own case.
assert src.count("gr_flip();") == 2
assert src.count("TimedFlip();") == 6
with tempfile.TemporaryDirectory() as work:
    exe = work + "/preview"
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-x", "c++", "-", "-o", exe],
                   input=code, text=True, check=True)
    raise SystemExit(subprocess.run([exe]).returncode)
