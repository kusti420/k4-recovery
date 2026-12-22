#pragma once
#include "data_lock.h"
#include "command_unlock.h"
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
  // The draw thread formats the clock (localtime_r reads TZ) and reads these
  // settings every frame: setenv may move the environment under it.
  ui->WithDrawLock([&] {
    Current() = s;
    setenv("TZ", ZoneTz(s.zone), 1);
    tzset();
  });
  ui->ApplyDisplaySettings(s.brightness, s.dim);
  android::base::SetMinimumLogSeverity(s.verbose ? android::base::VERBOSE : android::base::INFO);
  if (adb) SetAdb(s.adb);
}

// The phone's time and zone (clock_fix.h): from /data when it is mounted,
// else the /cache copy. Called at start and after every /data mount; the draw
// thread reads the result and TZ, so both change under the draw lock.
inline RecoveryUI*& ClockUi() { static RecoveryUI* ui = nullptr; return ui; }
inline void SyncClock(RecoveryUI* ui, const char* why) {
  if (!ui) return;
  ClockUi() = ui;
  clock_fix::Report r;
  ui->WithDrawLock([&] {
    r = clock_fix::Sync();
    setenv("TZ", ZoneTz(Current().zone), 1);
    tzset();
  });
  const auto& k = clock_fix::Known();
  LOG(INFO) << "Clock (" << why << "): " << (r.time_set ? "set " + std::to_string(r.before) + " -> " +
                                                std::to_string(r.after) + " from " + r.time_src
                                          : k.time_ok ? "right (" + k.time_src + ")" : "unknown")
            << (r.error.empty() ? "" : ", " + r.error) << "; zone "
            << (k.zone.empty() ? "unknown" : k.zone + (r.zone_src.empty() ? "" : " from " + r.zone_src));
}

// After a /data mount (any path: automount, Mount page, unlock).
inline void SyncClock(const char* why) { SyncClock(ClockUi(), why); }

// At start: /cache only, never /data.
inline void ApplyAtStart(RecoveryUI* ui) {
  Settings s;
  if (ensure_path_mounted("/cache") == 0) {
    choice_store::Prepare();
    s = Load();
  }
  LOG(INFO) << "Settings: zone=" << s.zone << " dim=" << s.dim << " adb=" << s.adb;
  // ADB is open by default: touch adbd at start only when it was turned off.
  Apply(ui, s, false);
  ThemeAtStart(Current());
  if (!s.adb) SetAdb(false);
  SyncClock(ui, "start");
}

inline bool Store(const Settings& s) {
  if (ensure_path_mounted("/cache") != 0) return false;
  return choice_store::Ensure() && Save(s);
}

inline bool RebootAfterSideload() { return Current().sideload_reboot; }

// Keeps the screen from dimming while a sideload waits on its Cancel menu.
struct AwakeWhileInstalling {
  explicit AwakeWhileInstalling(RecoveryUI* ui) : ui_(ui) { ui_->SetKeepAwake(Current().install_awake); }
  ~AwakeWhileInstalling() { ui_->SetKeepAwake(false); }
  RecoveryUI* ui_;
};

inline LogSave SaveLogTo(int where) {
  if (where == kLogCache) {
    const bool ready = ensure_path_mounted("/cache") == 0 && (mkdir("/cache/recovery", 0770) == 0 || errno == EEXIST);
    return SaveLogInto("/tmp/recovery.log", "/cache/recovery", "/cache", ready);
  }
  const auto internal = command_unlock::InternalStorage();
  if (where == kLogSdcard && DataLocked()) {
    LogSave r;
    r.dest = internal + "/" + kLogName;
    r.reason = kDataLockedText;
    return r;
  }
  const bool ready = ensure_path_mounted("/data") == 0 && command_unlock::InternalAvailable() &&
                     access(internal.c_str(), W_OK) == 0;
  return SaveLogInto("/tmp/recovery.log", internal, "Internal storage", ready);
}

// FinishRecovery (each return to the menu and the exit): copy this session's
// log when asked. A failure is printed once, not only logged.
inline void SaveLogOnExit(RecoveryUI* ui) {
  static std::string last_failure;
  const int where = Current().save_log;
  if (where == kLogOff) return;
  const LogSave r = SaveLogTo(where);
  if (r.ok) {
    LOG(INFO) << LogSaveText(r);
    last_failure.clear();
    return;
  }
  LOG(WARNING) << LogSaveText(r);
  if (r.reason != last_failure) ui->Print("%s\n", LogSaveText(r).c_str());
  last_failure = r.reason;
}

// Settings -> Save log now: internal storage when it is usable, else /cache.
inline void SaveLogNow(Device* device) {
  LogSave r = SaveLogTo(kLogSdcard);
  if (!r.ok) {
    const LogSave cache = SaveLogTo(kLogCache);
    if (cache.ok) r = cache;
    else r.reason += ". " + cache.reason;
  }
  LOG(INFO) << LogSaveText(r);
  std::vector<std::string> headers{ r.ok ? "Log saved" : "Log not saved" };
  ui_strings::Wrap(r.ok ? r.dest : r.reason, &headers);
  device->GetUI()->ShowMenu(
      headers, { "OK" }, 0, true,
      std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2));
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
    const std::vector<std::string> headers = Headers(s, AdbRunning());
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
        case kSaveNow:
          SaveLogNow(device);
          continue;
        case kReset:
          if (!AskReset(device)) continue;
          s = Settings();
          if (ApplyTheme) ApplyTheme("default");
          s.theme = ShownTheme();
          ui->Print("%s\n", ui_strings::kResetSettings.done);
          break;
        case kAutomount: s.automount = !s.automount; break;
        case kJoel: s.joel = !s.joel; break;
      }
    }
    if (s == before && chosen != kReset) continue;
    Apply(ui, s);
    if (!Store(s)) ui->Print("Could not save settings to %s\n", kFile.c_str());
  }
}

}  // namespace custom_settings
