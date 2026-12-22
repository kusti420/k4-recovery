#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
# These themes may not regress: any art-check hit fails the run.
export ART_STRICT_THEMES="${ART_STRICT_THEMES-brutalist-type default terminal-cli material-you-pills retro-crt timeline-stepper dashboard-gauges card-stack dot-matrix ios-sheets minimal-mono bottom-sheet-activity split-console radial-menu e-ink-paper industrial-hud oneui-native memeui}"
python3 -I tests/custom/aftermath.py
python3 -I tests/custom/theme_paths.py
python3 -I tests/custom/persist.py
python3 -I tests/custom/cache_keep.py
python3 -I tests/custom/theme_build.py
python3 -I tests/custom/locale_flips.py
LC_ALL=C python3 -I tests/custom/theme_reentry.py
bash tests/custom/layout_controls.sh
bash tests/custom/resume_touch.sh
python3 -I tests/custom/bcb_start.py
python3 -I tests/custom/sideload_reset.py
work=$(mktemp -d tests/custom/run.XXXXXXXX)
trap 'rm -rf "$work"' EXIT
g++ -DTEST_FULL -Wl,--wrap=mkostemp -Irecovery_ui/include -Wall -Wextra -Werror -std=c++17 tests/custom/durable.cpp -o "$work/full"
"$work/full"
for test in clock home manual image backup backup_set files file_ops install_queue terminal install_ux menu_rows input_wait durable mount_status logical_mount page_switch key_nav shot_request flip_capture size_text arbiter command_unlock install_console run_child volume_use; do
  g++ -fno-rtti -Irecovery_ui/include -Wall -Wextra -Werror -std=c++17 "tests/custom/$test.cpp" -o "$work/$test" -lcrypto
  "$work/$test"
  echo "PASS $test"
done
python3 -I tests/custom/installer_source.py
bash tests/custom/installer_paths.sh > "$work/installer_paths.inc"
g++ -fno-rtti -Irecovery_ui/include -I"$work" -Wall -Wextra -Werror -std=c++17 tests/custom/installer_console.cpp -o "$work/installer_console" $(pkg-config --cflags --libs cairo)
g++ -fno-rtti -Irecovery_ui/include -I"$work" -Wall -Wextra -Werror -std=c++17 tests/custom/sw_side.cpp -o "$work/sw_side" $(pkg-config --cflags --libs cairo)
installer_themes=(default)
for dir in themes/*/; do
  [[ -f "$dir/theme.conf" ]] || exit 1
  installer_themes+=("$(basename "$dir")")
done
if [[ -n ${INSTALLER_OUT:-} ]]; then mkdir -p "$INSTALLER_OUT"; fi
"$work/sw_side" "${installer_themes[@]}"
# Preserve the historical Print trace and replay the same timing with
# the current explicit recovery phase events as well.
sed -E 's/ ui Print ((Finding update package|Verifying update package|Installing update)\.\.\.)$/ ui InstallStatus \1/' tests/custom/traces/install230.trace > "$work/steps.trace"
test "$(grep -c ' ui InstallStatus ' "$work/steps.trace")" = 3
"$work/installer_console" "$work/steps.trace" tests/custom/traces/{install230,white230,synth-failed}.trace -- "${INSTALLER_OUT:-}" "${installer_themes[@]}"
g++ -fno-rtti -Irecovery_ui/include -O2 -std=c++17 -Wall -Wextra -Werror tests/custom/sw_long.cpp -o "$work/sw_long" $(pkg-config --cflags --libs cairo)
"$work/sw_long" "$work"
for check in sw_large sw_error; do
  g++ -fno-rtti -Irecovery_ui/include -I"$work" -O2 -std=c++17 -Wall -Wextra -Werror "tests/custom/$check.cpp" -o "$work/$check" $(pkg-config --cflags --libs cairo)
  "$work/$check" "${installer_themes[@]}"
done
python3 -I tests/custom/confirm.py
python3 -I tests/custom/strings.py
echo "PASS one confirm for every destructive action"
python3 tests/custom/transfer.py
bash tests/custom/init_rc.sh
bash tests/custom/installer_tmp.sh
bash tests/custom/sw_source.sh
bash tests/custom/sd_start.sh
bash tests/custom/map_tail.sh
bash tests/custom/adb_setting.sh
bash tests/custom/reboot_reason.sh
echo "PASS ADB setting re-applied after every sideload"
echo "PASS init.rc touch reprobe does not block init"
g++ -fno-rtti -Irecovery_ui/include -std=c++17 -Wall -Wextra -Werror tests/custom/render.cpp -o "$work/render" $(pkg-config --cflags --libs cairo)
"$work/render" "$work/home.png"
echo "PASS dashboard rendering and camera clearance"
g++ -fno-rtti -Irecovery_ui/include -std=c++17 -Wall -Wextra -Werror tests/custom/pages.cpp -o "$work/pages" $(pkg-config --cflags --libs cairo)
g++ -fno-rtti -Irecovery_ui/include -O2 -std=c++17 -Wall -Wextra -Werror tests/custom/font_grid.cpp -o "$work/font_grid" $(pkg-config --cflags --libs cairo)
"$work/font_grid" default $(cd themes && ls -d */ | tr -d /)
pages=${PAGES_OUT:-$work}
mkdir -p "$pages"
# Every theme too: text fit, camera, renders in $pages/<id>/pages-*.png.
"$work/pages" "$pages" $(cd themes && ls -d */ | tr -d / | grep -v '^$')
echo "PASS sub page rendering, row pitch and camera clearance"
g++ -fno-rtti -Irecovery_ui/include -O2 -std=c++17 -Wall -Wextra -Werror tests/custom/bench.cpp -o "$work/bench" $(pkg-config --cflags --libs cairo)
"$work/bench"
echo "PASS draw cost budget"
g++ -fno-rtti -Irecovery_ui/include -std=c++17 -Wall -Wextra -Werror tests/custom/settings.cpp -o "$work/settings" $(pkg-config --cflags --libs cairo)
settings_out=${SETTINGS_OUT:-$work}
mkdir -p "$settings_out"
"$work/settings" "$work" "$settings_out"
echo "PASS settings file and settings page rendering"
g++ -fno-rtti -Irecovery_ui/include -O2 -std=c++17 -Wall -Wextra -Werror tests/custom/picker.cpp -o "$work/picker" $(pkg-config --cflags --libs cairo)
# PICKER_OUT=dir keeps the gallery and preview renders (OUT/<theme>/*.png).
"$work/picker" ${PICKER_OUT:-}
echo "PASS theme picker: gallery, preview, keys only, cancel restores, draw cost"
g++ -fno-rtti -Irecovery_ui/include -std=c++17 -Wall -Wextra -Werror tests/custom/joel.cpp -o "$work/joel" $(pkg-config --cflags --libs cairo)
"$work/joel"
echo "PASS Joel off: no fish, no fish frames"
g++ -fno-rtti -Irecovery_ui/include -O2 -std=c++17 -Wall -Wextra -Werror tests/custom/fights.cpp -o "$work/fights" $(pkg-config --cflags --libs cairo)
g++ -fno-rtti -Irecovery_ui/include -O1 -std=c++17 -Wall -Wextra -Werror tests/custom/transitions.cpp -o "$work/transitions" $(pkg-config --cflags --libs cairo)
"$work/transitions" "${installer_themes[@]}"
g++ -fno-rtti -Irecovery_ui/include -O2 -std=c++17 -Wall -Wextra -Werror tests/custom/snapshot.cpp -o "$work/snapshot" $(pkg-config --cflags --libs cairo)
"$work/snapshot" "${installer_themes[@]}"
g++ -fno-rtti -Irecovery_ui/include -O2 -std=c++17 -Wall -Wextra -Werror tests/custom/minute.cpp -o "$work/minute" $(pkg-config --cflags --libs cairo)
"$work/minute" "${installer_themes[@]}"
g++ -fno-rtti -Irecovery_ui/include -O2 -std=c++17 -Wall -Wextra -Werror tests/custom/slots.cpp -o "$work/slots" $(pkg-config --cflags --libs cairo)
"$work/slots" "${installer_themes[@]}"
# FIGHTS_OUT=dir keeps the live/full pair of every fight found.
"$work/fights" default $(cd themes && ls -d */ | tr -d / | grep -v '^$')
echo "PASS no fights: every live frame on a two-flip-old buffer equals the full frame of that instant"
g++ -fno-rtti -Irecovery_ui/include -std=c++17 -Wall -Wextra -Werror tests/custom/rain.cpp -o "$work/rain" $(pkg-config --cflags --libs cairo)
"$work/rain"
echo "PASS rain layer: moves between steps, same clock same frame, off without rain_font"
python3 -I tests/custom/theme_pngs.py
echo "PASS theme images load in minui"
g++ -fno-rtti -Irecovery_ui/include -O2 -std=c++17 -Wall -Wextra -Werror tests/custom/themes.cpp -o "$work/themes" $(pkg-config --cflags --libs cairo)
# THEMES_OUT=dir keeps the renders (home, install, sub page, console per theme).
"$work/themes" ${THEMES_OUT:-}
echo "PASS every theme: geometry, keys and touch, Activity, camera clearance, draw budget"
g++ -fno-rtti -Irecovery_ui/include -std=c++17 -Wall -Wextra -Werror tests/custom/text.cpp -o "$work/text" $(pkg-config --cflags --libs cairo)
text_out=${TEXT_OUT:-$work}
mkdir -p "$text_out"
"$work/text" "$text_out"
echo "PASS installer output keeps its columns"
g++ -fno-rtti -Irecovery_ui/include -O2 -std=c++17 -Wall -Wextra -Werror tests/custom/align.cpp -o "$work/align" $(pkg-config --cflags --libs cairo)
"$work/align" >/dev/null
echo "PASS content-dependent alignment: version banner columns, right edges, centres in every theme"
g++ -fno-rtti -Irecovery_ui/include -std=c++17 -Wall -Wextra -Werror tests/custom/sideload.cpp -o "$work/sideload" $(pkg-config --cflags --libs cairo)
sideload_out=${SIDELOAD_OUT:-$work}
mkdir -p "$sideload_out"
"$work/sideload" "$sideload_out"
echo "PASS sideload Activity phases on the command and menu paths"
g++ -fno-rtti -Irecovery_ui/include -std=c++17 -Wall -Wextra -Werror tests/custom/stale_text.cpp -o "$work/stale_text" $(pkg-config --cflags --libs cairo)
"$work/stale_text"
g++ -fno-rtti -Irecovery_ui/include -std=c++17 -Wall -Wextra -Werror tests/custom/slab.cpp -o "$work/slab" $(pkg-config --cflags --libs cairo)
"$work/slab"
echo "PASS no stale state text after unlock, mounts and sideload"
bash tests/custom/skip.sh
bash tests/custom/retry.sh > "$work/retry.inc"
g++ -I"$work" -fno-rtti -Irecovery_ui/include -std=c++17 -Wall -Wextra -Werror tests/custom/credential.cpp -o "$work/credential" $(pkg-config --cflags --libs cairo)
g++ -I"$work" -fno-rtti -Irecovery_ui/include -std=c++17 -Wall -Wextra -Werror tests/custom/sw_lock.cpp -o "$work/sw_lock" $(pkg-config --cflags --libs cairo)
"$work/sw_lock" "${installer_themes[@]}"
cred_out=${CREDENTIAL_OUT:-$work}
mkdir -p "$cred_out"
"$work/credential" "$cred_out" $(cd themes && ls -d */ | tr -d / | grep -v '^$')
# A wrong PIN keeps the prompt up while it is checked; taps made then reach the
# retry (no FlushKeys on a retry), and a success closes it.
awk '/^bool ScreenRecoveryUI::AskCredential/,/^}/' recovery_ui/screen_ui.cpp | grep -q 'if (attempts == 0) FlushKeys();' &&
  ! awk '/^bool ScreenRecoveryUI::AskCredential/,/^}/' recovery_ui/screen_ui.cpp | grep -q '^  FlushKeys();' &&
  grep -q 'ui->EndCredential();' data_decrypt.cpp || {
  echo "FAIL unlock prompt: retry drops taps made during the check, or a success leaves it open" >&2; exit 1; }
echo "PASS unlock prompt keeps taps made during the check"
g++ -std=c++17 -Wall -Wextra -Werror tests/custom/bcb_keep.cpp -o "$work/bcb_keep"
"$work/bcb_keep"
# recovery_main must not write the BCB back for a plain recovery boot.
grep -q 'bcb_keep::ClearAtStart' recovery_main.cpp || {
  echo "FAIL recovery_main.cpp: plain boot-recovery BCB written back (reboot returns to recovery)" >&2; exit 1; }
# Command-file installs: user 0 locked asks for the screen lock first, and a
# failed or skipped install stays in recovery (no debuggable-only text, no reboot);
# a successful one hides the text the prompt showed, so it reboots.
grep -q 'command_unlock::Prepare(update_package' recovery.cpp &&
  grep -q 'ui->ShowText(command_unlock::ShowMenuAfter(status == INSTALL_SUCCESS) &&' recovery.cpp &&
  ! grep -q 'IsRoDebuggable()) {' recovery.cpp || {
  echo "FAIL command-file install: no unlock prompt before a locked package, or a failure reboots, or a success stays" >&2; exit 1; }
echo "PASS command-file install asks for the lock and stays on failure"
# The command file's package path goes through the one resolver before the
# gate and the installer see it (/sdcard has no volume in recovery's fstab).
grep -q 'resolved = command_unlock::Resolve(optarg);' recovery.cpp &&
  grep -q 'update_package = resolved.c_str();' recovery.cpp || {
  echo "FAIL command-file install: the package path is not resolved once for the gate and the installer" >&2; exit 1; }
echo "PASS one package path resolver for the unlock gate and the installer"
# Installs draw by install_console::Shown (no styled hero), and the input
# thread handles the Console button while nobody reads the queue.
grep -q 'if (OnInstallInput(InputEvent(pos))) return;' recovery_ui/ui.cpp &&
  grep -q 'OnInstallInput(InputEvent(key_code))' recovery_ui/ui.cpp &&
  [ "$(grep -c 'install_console::Shown(show_text, console_open_, Styled())' recovery_ui/screen_ui.cpp)" = 2 ] &&
  ! grep -q 'DrawInstallHero();' recovery_ui/screen_ui.cpp &&
  grep -q 'console_open_ = install_console_ = true;' recovery_ui/screen_ui.cpp || {
  echo "FAIL install page: a styled install can draw the hero, or Console is not handled during the install" >&2; exit 1; }
echo "PASS install page: the console on every path, Console works during the install"
bash tests/datadecrypt/run.sh
# Pages that mount a removable volume go through volume_use (automount may hold it).
for f in recovery_ui/custom_backup.h recovery_ui/custom_backup_set.h recovery_ui/custom_install_queue.h; do
  if grep -q 'volumeMount(' "$f" && ! grep -q 'volume_use::Acquire' "$f"; then
    echo "FAIL $f mounts a volume without volume_use::Acquire" >&2; exit 1; fi
done
echo "PASS volumes that automount holds are reused, not mounted twice"
# Host tests share /tmp with every other checkout: the Activity panel reads its
# progress files below tmp_dir_ (a private dir in tests), never a literal /tmp path.
if grep -n 'read_activity("/tmp/' recovery_ui/dashboard.inc; then
  echo "FAIL dashboard.inc reads a progress file from the host /tmp (flaky host tests)" >&2; exit 1; fi
if grep -n '= "/tmp/' tests/custom/mock_ui.h; then
  echo "FAIL mock_ui.h reads a file from the host /tmp (other runs write there)" >&2; exit 1; fi
echo "PASS progress files read below tmp_dir_, mock files private"
# Host tests run on a simulated wall clock (wall_now in mock_ui.h): a status
# line stamped with the real clock reads as stale or from the future.
if grep -n 'sideload_status::Write(' tests/custom/*.cpp | grep -v 'wall_now()'; then
  echo "FAIL a host test writes sideload status with the real clock (pass wall_now())" >&2; exit 1; fi
echo "PASS host tests stamp status lines with the simulated clock"
# Real installs replayed (traces/*.trace from extract.py: the update-binary's
# command stream with its timing) through the real Activity, arbiter and the
# progress bodies of screen_ui.cpp, every theme, simulated clock: no visible
# attribute may go A->B->A within 3 s or change more than twice a second
# (oscillation.h). The planted trace must stay red: the check can see a flip.
bash tests/custom/screen_progress.sh > "$work/screen_progress.inc"
g++ -fno-rtti -Irecovery_ui/include -I"$work" -O2 -std=c++17 -Wall -Wextra -Werror tests/custom/replay.cpp -o "$work/replay" $(pkg-config --cflags --libs cairo)
all_themes="default $(cd themes && ls -d */ | tr -d / | tr '\n' ' ')"
"$work/replay" "$work/steps.trace" $(ls tests/custom/traces/*.trace | grep -v /plant-) -- $all_themes
for plant in tests/custom/traces/plant-*.trace; do
  if "$work/replay" --quiet "$plant" -- default >"$work/plant.out" 2>&1 || ! grep -q '^HITS ' "$work/plant.out"; then
    echo "FAIL replay: the planted flip $plant is not caught (oscillation check blind)" >&2; exit 1; fi
done
echo "PASS replayed installs: no visible attribute flips back and forth (planted flip caught)"
# An install from storage: once the result is up the panel never goes back to a
# running state before the reboot. 52de877b's fuse server wrote "Receiving" for a
# local package on every read, after install.cpp's "Done" too: two writers of one
# status file, the slab flipped white/orange at the end (the owner's report). The
# control trace starts a second install after Done, so it must leave Done (the
# check can see leaving); the storage, fuse-tail and late-fuse traces must not.
leaves_done() { REPLAY_DEBUG=1 "$work/replay" "$1" -- brutalist-type 2>&1 |
  awk '$2 == 2 && /Install complete/ {done = 1} done && /^ *[0-9]/ && $2 == 1 {bad = 1} END {exit bad ? 0 : 1}'; }
if leaves_done tests/custom/traces/storage-tail.trace || leaves_done tests/custom/traces/fuse-tail.trace ||
   leaves_done tests/custom/traces/late-fuse.trace || ! leaves_done tests/custom/traces/control-next-install.trace; then
  echo "FAIL storage install: the panel leaves Done before the reboot (or the check cannot see it)" >&2; exit 1; fi
grep -q 'if (!fd->provider->ReportsReceiving()) return;' fuse_sideload/fuse_sideload.cpp &&
  [ "$(grep -l 'ReportsReceiving() const override { return true; }' fuse_sideload/include/*.h minadbd/*.h)" = minadbd/fuse_adb_provider.h ] &&
  ! grep -q 'sideload_status::Write' install/install.cpp || {
  echo "FAIL sideload status: a second writer (a local fuse package, or install.cpp's result)" >&2; exit 1; }
echo "PASS storage install: Done stays until the reboot; the sideload status file has one writer at a time"
# adb sideload: the replay clears the transfer status when a result arrives
# because adb_install.cpp does; if the code stops doing it, the model lies.
grep -q 'if (sideload_round.installed) sideload_status::Clear();' install/adb_install.cpp &&
  grep -q 's.state == "Receiving" && !sideload_round.installed' install/adb_install.cpp || {
  echo "FAIL adb sideload: the transfer status outlives the install (Receiving replaces the result)" >&2; exit 1; }
# One writer per state file the screen reads (writers.py): a second process
# writing the same status (fuse_sideload's "Receiving" over install.cpp's
# "Done") is a flicker no frame test sees. Allowlist only with a reason.
python3 -I tests/custom/writers.py --selftest
python3 -I tests/custom/writers.py . $(test -d ../../packages/modules/adb/daemon && echo --extra ../../packages/modules/adb/daemon)
echo "PASS every state file the UI reads has one writer (or an explained set)"
