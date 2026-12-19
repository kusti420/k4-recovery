#pragma once
// Settings page and the hooks that apply settings. Included by recovery.cpp only.
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>

#include <string>
#include <vector>

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/properties.h>

#include "recovery_ui/custom_settings.h"
#include "recovery_ui/device.h"
#include "recovery_ui/ui.h"
#include "recovery_ui/ui_strings.h"
#include "recovery_utils/roots.h"

namespace custom_settings {

inline bool AdbRunning() {
  return android::base::GetProperty("init.svc.adbd", "") == "running";
}

inline void SetAdb(bool on) {
  if (on == AdbRunning()) return;
  android::base::SetProperty(on ? "ctl.start" : "ctl.stop", "adbd");
  android::base::WaitForProperty("init.svc.adbd", on ? "running" : "stopped", std::chrono::seconds(3));
}

// ApplyFromAdb puts sys.usb.config back at the end, and init starts adbd with
// it. Turned off in Settings stays off: wait for that start, then stop it.
// Every ApplyFromAdb call is followed by this (tests/custom/adb_setting.sh).
inline void KeepAdbSettingAfterSideload() {
  if (Current().adb) return;
  android::base::WaitForProperty("init.svc.adbd", "running", std::chrono::seconds(3));
  SetAdb(false);
}

inline void Apply(RecoveryUI* ui, const Settings& s, bool adb = true) {
  Current() = s;
  setenv("TZ", ZoneTz(s.zone), 1);
  tzset();
  ui->ApplyDisplaySettings(s.brightness, s.dim);
  android::base::SetMinimumLogSeverity(s.verbose ? android::base::VERBOSE : android::base::INFO);
  if (adb) SetAdb(s.adb);
}

// At start: /cache only, never /data.
inline void ApplyAtStart(RecoveryUI* ui) {
  Settings s;
  if (ensure_path_mounted("/cache") == 0) s = Load();
  LOG(INFO) << "Settings: zone=" << s.zone << " dim=" << s.dim << " adb=" << s.adb;
  // ADB is open by default: touch adbd at start only when it was turned off.
  Apply(ui, s, false);
  ThemeAtStart(Current());
  if (!s.adb) SetAdb(false);
}

inline bool Store(const Settings& s) {
  if (ensure_path_mounted("/cache") != 0) return false;
  mkdir("/cache/recovery", 0770);
  return Save(s);
}

inline bool RebootAfterSideload() { return Current().sideload_reboot; }

// Keeps the screen from dimming while a sideload waits on its Cancel menu.
struct AwakeWhileInstalling {
  explicit AwakeWhileInstalling(RecoveryUI* ui) : ui_(ui) { ui_->SetKeepAwake(Current().install_awake); }
  ~AwakeWhileInstalling() { ui_->SetKeepAwake(false); }
  RecoveryUI* ui_;
};

// FinishRecovery: copy this session's log when asked.
inline void SaveLogOnExit() {
  const int where = Current().save_log;
  if (where == kLogOff) return;
  std::string log;
  if (!android::base::ReadFileToString("/tmp/recovery.log", &log)) return;
  std::string dest;
  if (where == kLogCache && ensure_path_mounted("/cache") == 0) {
    dest = "/cache/recovery/k4-recovery.log";
  } else if (where == kLogSdcard && ensure_path_mounted("/data") == 0 &&
             access("/data/media/0", W_OK) == 0) {
    dest = "/data/media/0/k4-recovery.log";
  }
  if (dest.empty() || !android::base::WriteStringToFile(log, dest)) {
    LOG(WARNING) << "Could not save the recovery log";
    return;
  }
  LOG(INFO) << "Saved the recovery log to " << dest;
}

// A list of every value of one setting, the current one highlighted and
// marked. Back (or hold power) leaves it unchanged.
inline void ValueSheet(Device* device, int row, Settings& s) {
  const Choice c = Choices(row, s);
  const size_t chosen = device->GetUI()->ShowMenu(
      { c.title + ": " + c.values[c.current] }, SheetRows(c), c.current, true,
      std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2));
  if (chosen < c.values.size()) ApplyChoice(row, chosen, s);
}

inline bool AskReset(Device* device) {
  const auto& c = ui_strings::kResetSettings;
  return device->GetUI()->ShowMenu(
             ui_strings::Headers(c), ui_strings::Items(c), 0, true,
             std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2)) ==
         ui_strings::kYes;
}

// One row per setting. On/off rows flip; rows with more values open a sheet
// of every value; Theme opens the previewing theme picker.
inline void SettingsPage(Device* device) {
  RecoveryUI* ui = device->GetUI();
  Settings s = Current();
  s.theme = ShownTheme();
  size_t selected = 0;
  for (;;) {
    const std::vector<std::string> headers{ "Settings" };
    const size_t chosen = ui->ShowMenu(
        headers, Rows(s, AdbRunning()), selected, false,
        std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2));
    if (chosen == static_cast<size_t>(Device::kGoBack) || chosen == static_cast<size_t>(Device::kGoHome) ||
        chosen == static_cast<size_t>(RecoveryUI::KeyError::INTERRUPTED) ||
        chosen == static_cast<size_t>(RecoveryUI::KeyError::TIMED_OUT) || chosen >= kRows)
      return;
    selected = chosen;
    const Settings before = s;
    if (HasSheet(static_cast<int>(chosen))) {
      ValueSheet(device, static_cast<int>(chosen), s);
    } else {
      switch (chosen) {
        case kClock: s.clock24 = !s.clock24; break;
        case kVibe: s.vibrate = !s.vibrate; break;
        case kTheme:
          ui->ShowThemePicker();  // stores the theme itself
          s.theme = ShownTheme();
          continue;
        case kAdb: s.adb = !s.adb; break;
        case kSideload: s.sideload_reboot = !s.sideload_reboot; break;
        case kAwake: s.install_awake = !s.install_awake; break;
        case kVerbose: s.verbose = !s.verbose; break;
        case kReset:
          if (!AskReset(device)) continue;
          s = Settings();
          if (ApplyTheme) ApplyTheme("default");
          s.theme = ShownTheme();
          ui->Print("%s\n", ui_strings::kResetSettings.done);
          break;
      }
    }
    if (s == before && chosen != kReset) continue;
    Apply(ui, s);
    if (!Store(s)) ui->Print("Could not save settings to %s\n", kFile);
  }
}

}  // namespace custom_settings
