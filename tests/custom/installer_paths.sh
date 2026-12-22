#!/bin/bash
# Copies the install console's writers out of the real sources for the host
# test (tests/custom/installer_console.cpp): install.cpp's statement for the
# updater's "ui_print" command, and ScreenRecoveryUI's BeginOperation,
# EndOperation and (when it exists) InstallerPrint. The test runs the phone's code.
#   installer_paths.sh [tree] > installer_paths.inc
set -euo pipefail
tree=${1:-.}
src=$tree/recovery_ui/screen_ui.cpp
body() { awk -v s="^void ScreenRecoveryUI::$1\\\\(" '$0 ~ s {on=1} on {print} on && /^}/ {exit}' "$src"; }
{
  echo 'bool pending_sideload_ = false; bool host_sideload_wake_ = false; bool SideloadWakePending() const { return host_sideload_wake_; }'
  for f in CommandInstallPreview EndCredential BeginOperation EndOperation SideloadWaiting EnterSideloadWaitingLocked RecordStepLocked InstallStatus InstallerPrint; do body "$f"; done | sed -e 's/ScreenRecoveryUI:://' \
    -e 's/std::lock_guard<std::mutex> lg(updateMutex);//'
  # Replay the modal boundaries without blocking for hardware input.
  echo '#ifdef TEST_LOCK_TRANSITIONS'
  echo 'void OpenPrompt(credential::Kind k, const std::string& title, const std::string& message, const std::string& error, int attempts) {'
  sed -n '/^bool ScreenRecoveryUI::AskCredential(/,/^  credential::Result result/ { /^    cred_pad_ = credential::Pad();/,/^    update_screen_locked();/p; }' "$src"
  echo '}'
  echo 'void SkipPrompt() {'
  sed -n '/^bool ScreenRecoveryUI::AskCredential(/,/^  return submit;/ { /^    cred_open_ = false;/,/^  }/ { /^  }/!p; }; }' "$src"
  echo 'update_screen_locked(); }'
  echo '#endif'
  # Command-file unlock: the UI calls before asking and before reboot/menu.
  echo 'void BeforeUnlock() { auto* ui = this; (void)ui;'
  awk '/hooks.prompt = /{on=1} on && /ui->(ShowText|CommandInstallPreview)/{print} on && /return data_unlock_prompt/{exit}' "$tree/recovery.cpp"
  echo '}'
  echo 'void FinishPreview() { auto* ui = this; (void)ui;'
  grep -F 'ui->CommandInstallPreview(false);' "$tree/recovery.cpp" || :
  echo '}'
  # install.cpp: the statement(s) of the ui_print branch, up to the next command.
  echo 'void UpdaterUiPrint(const std::string& line, size_t space) {'
  echo '  auto* ui = this;'
  awk '/command == "ui_print"\) \{/ {on=1; next} on && /\} else if \(command ==/ {exit} on && !/^ *\/\// {print}' \
    "$tree/install/install.cpp"
  echo '}'

}
