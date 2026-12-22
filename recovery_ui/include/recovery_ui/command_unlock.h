#pragma once
// A command-file install (--update_package) from user 0's storage needs that
// storage unlocked first: with the screen lock not given, the file names stay
// encrypted, the path cannot be resolved and the install aborts (K4 9.3.230 on
// a phone with a pattern). Prepare() mounts /data, asks for the screen lock
// with the normal unlock prompt while user 0 is locked, and tells the caller
// whether the install can go on. A skipped prompt is an error the user sees in
// the menu, never a silent reboot.
#include <functional>
#include <string>

#include "data_lock.h"
#include "ui_text.h"
#include "volume_use.h"

namespace command_unlock {

// Recovery has no Android storage daemon. init creates an empty /sdcard on
// the ramdisk, so even a readable /sdcard is not proof of mounted storage.
inline std::string InternalStorage() {
  return "/data/media/0";
}

// Menu destinations require a real mount and an unlocked user. Command paths
// must resolve before this check, so Prepare can mount and prompt for them.
inline bool InternalAvailable() {
  return volume_use::MountedAt("/data") && !DataLocked();
}

// The one path resolver for a command-file package: the unlock gate and the
// installer (SetupPackageMount) see the same path. Android's names for user
// storage have no volume in recovery's fstab ("unknown volume for path
// [/sdcard/...]", 2026-12-19): /sdcard/X and /storage/emulated/N/X are
// /data/media/0/X and /data/media/N/X on /data.
inline std::string Resolve(const std::string& path) {
  if (path == "/sdcard" || path.compare(0, 8, "/sdcard/") == 0)
    return InternalStorage() + path.substr(7);
  constexpr const char* kEmulated = "/storage/emulated/";
  const size_t n = std::string(kEmulated).size();
  if (path.compare(0, n, kEmulated) == 0) {
    const size_t slash = path.find('/', n);
    const std::string user = path.substr(n, slash == std::string::npos ? std::string::npos : slash - n);
    if (user == "0")
      return InternalStorage() + (slash == std::string::npos ? "" : path.substr(slash));
    if (!user.empty() && user.find_first_not_of("0123456789") == std::string::npos && slash != std::string::npos)
      return "/data/media/" + user + path.substr(slash);
  }
  return path;
}

// Paths that live in user 0's file-based-encrypted storage (after Resolve).
inline bool NeedsUserStorage(const std::string& path) {
  return Resolve(path).compare(0, 12, "/data/media/") == 0;
}

// Any path on /data needs /data mounted (decrypting mount).
inline bool NeedsData(const std::string& path) {
  return path.compare(0, 6, "/data/") == 0 || NeedsUserStorage(path);
}

struct Hooks {
  std::function<bool(std::string*)> mount;  // mount_data(); may be empty
  std::function<bool()> locked;             // DataLocked()
  std::function<bool()> prompt;             // data_unlock_prompt(); true when unlocked
  // Console line (ui->Print). Only the result goes there: the prompt page itself
  // says what to enter, and a "enter the screen lock" line left in the console
  // was wrong once the lock was given (ui_text.h).
  std::function<void(const std::string&)> say;
};

enum class Gate { kInstall, kSkipped };

constexpr const char* kSkippedText =
    "Install aborted. Unlock skipped, internal storage is locked. "
    "Unlock data in Mount > Data, then install it from the menu.";

inline Gate Prepare(const std::string& path, const Hooks& h, std::string* message) {
  if (!NeedsData(path)) return Gate::kInstall;
  if (h.mount) {
    std::string why;
    h.mount(&why);
  }
  if (!NeedsUserStorage(path) || !h.locked || !h.locked()) return Gate::kInstall;
  if (h.prompt && h.prompt()) {
    if (h.say) h.say(ui_text::kUnlocked);
    return Gate::kInstall;
  }
  if (message) *message = kSkippedText;
  return Gate::kSkipped;
}

// A failed command-file install stays in recovery with the error on screen.
// Only an explicit retry reboot (I/O error, bounded) leaves without the user.
inline bool StayAfterFailure(bool retry_reboot) {
  return !retry_reboot;
}

// After a command-file install: the menu stays only when it failed or was
// skipped. A success reboots like stock, even though the unlock prompt turned
// the text screen on (9.3.230 on the daily: installed, then sat in the menu).
inline bool ShowMenuAfter(bool success) { return !success; }

}  // namespace command_unlock
