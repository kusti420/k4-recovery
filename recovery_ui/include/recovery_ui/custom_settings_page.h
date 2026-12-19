#pragma once
#include "data_lock.h"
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
  if (dest.empty() && where == kLogSdcard && DataLocked()) {
    LOG(WARNING) << "Could not save the recovery log to internal storage: " << kDataLockedText;
    return;
  }
  if (dest.empty() || !android::base::WriteStringToFile(log, dest)) {
    LOG(WARNING) << "Could not save the recovery log";
    return;
  }
  LOG(INFO) << "Saved the recovery log to " << dest;
}

// One row per setting; selecting a row (tap or power key) steps it to the next value.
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
    switch (chosen) {
      case kZone: s.zone = NextZone(s.zone); break;
      case kClock: s.clock24 = !s.clock24; break;
      case kBright: {
        constexpr int kSteps[] = {0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100};
        s.brightness = Next(kSteps, s.brightness);
        break;
      }
      case kDimRow: s.dim = Next(kDim, s.dim); break;
      case kVibe: s.vibrate = !s.vibrate; break;
      case kTheme: StepTheme(s); break;
      case kAdb: s.adb = !s.adb; break;
      case kSideload: s.sideload_reboot = !s.sideload_reboot; break;
      case kAwake: s.install_awake = !s.install_awake; break;
      case kVerbose: s.verbose = !s.verbose; break;
      case kAutomount: s.automount = !s.automount; break;
      case kSaveLog: s.save_log = (s.save_log + 1) % 3; break;
      case kReset:
        s = Settings();
        if (ApplyTheme) ApplyTheme("default");
        s.theme = ShownTheme();
        break;
    }
    Apply(ui, s);
    if (!Store(s)) ui->Print("Could not save settings to %s\n", kFile);
  }
}

}  // namespace custom_settings
