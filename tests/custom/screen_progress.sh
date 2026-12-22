#!/bin/bash
# Copies the progress and print bodies out of the real screen_ui.cpp for the
# host replay (tests/custom/replay.cpp), so the replay runs the phone's code,
# not a model of it: SetBackground, SetProgressType, ShowProgress, SetProgress,
# the step/error part of PrintV and the timed advance of ProgressThreadLoop.
#   screen_progress.sh [screen_ui.cpp] > screen_progress.inc
set -euo pipefail
src=${1:-recovery_ui/screen_ui.cpp}
body() { awk -v s="^void ScreenRecoveryUI::$1\\\\(" '$0 ~ s {on=1} on {print} on && /^}/ {exit}' "$src"; }
{
  for f in FeedOperationProgress SetBackground SetProgressType ShowProgress SetProgress RecordStepLocked InstallStatus InstallerPrint; do body "$f"; done
  # PrintV up to the text buffer part (the screen text itself is not replayed).
  awk '/^void ScreenRecoveryUI::PrintV\(/ {on=1} on && /^  if \(text_rows_ > 0/ {print "}"; exit} on {print}' "$src"
  echo 'void TimedAdvance() {'
  echo '  bool animated = true, redraw = false;'
  awk '/move the progress bar forward on timed intervals/ {on=1} on && /^      if \(redraw\)/ {exit} on {print}' "$src"
  echo '  (void)redraw;'
  echo '}'
} | sed -e 's/ScreenRecoveryUI:://' -e 's/std::lock_guard<std::mutex> lg(updateMutex);//' \
        -e 's/(ProgressType type)/(int type)/' -e 's/(Icon icon)/(int icon)/'
# install.cpp maps the updater's "progress <frac> <secs>" with this constant.
grep -o 'static constexpr float VERIFICATION_PROGRESS_FRACTION = [0-9.]*;' "$(dirname "$src")/../install/install.cpp"
