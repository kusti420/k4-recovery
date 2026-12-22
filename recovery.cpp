/*
 * Copyright (C) 2007 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "recovery.h"

#include <errno.h>
#include <getopt.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <functional>
#include <mutex>
#include <thread>
#include <iterator>
#include <memory>
#include <regex>
#include <string>
#include <vector>

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/properties.h>
#include <android-base/stringprintf.h>
#include <android-base/strings.h>
#include <cutils/properties.h> /* for property_list */
#include <fs_mgr/roots.h>
#include <volume_manager/VolumeManager.h>
#include <ziparchive/zip_archive.h>

#include "bootloader_message/bootloader_message.h"
#include "install/adb_install.h"
#include "install/fuse_install.h"
#include "install/virtiofs_install.h"
#include "install/install.h"
#include "install/snapshot_utils.h"
#include "install/wipe_data.h"
#include "install/wipe_device.h"
#include "otautil/error_code.h"
#include "otautil/package.h"
#include "otautil/paths.h"
#include "otautil/sysutil.h"
#include "recovery_ui/screen_ui.h"
#include "recovery_ui/data_lock.h"
#include "recovery_ui/command_unlock.h"
#include "recovery_ui/volume_use.h"
#include "recovery_ui/ui.h"
#include "recovery_ui/custom_files.h"
#include "recovery_ui/install_ux.h"
#include "recovery_ui/custom_image.h"
#include "recovery_ui/custom_backup.h"
#include "recovery_ui/custom_backup_set.h"
#include "recovery_ui/custom_install_queue.h"
#include "recovery_ui/custom_terminal.h"
#include "recovery_ui/custom_settings_page.h"
#include "recovery_ui/mount_status.h"
#include "recovery_ui/logical_mount.h"
#include "recovery_ui/ui_strings.h"
#include "recovery_utils/battery_utils.h"
#include "recovery_utils/logging.h"
#include "recovery_utils/roots.h"
#include "volclient.h"

using android::volmgr::VolumeManager;
using android::volmgr::VolumeInfo;

static constexpr const char* COMMAND_FILE = "/cache/recovery/command";
static constexpr const char* LAST_KMSG_FILE = "/cache/recovery/last_kmsg";
static constexpr const char* LAST_LOG_FILE = "/cache/recovery/last_log";
static constexpr const char* LOCALE_FILE = "/cache/recovery/last_locale";

static constexpr const char* CACHE_ROOT = "/cache";

static bool save_current_log = false;

/*
 * The recovery tool communicates with the main system through /cache files.
 *   /cache/recovery/command - INPUT - command line for tool, one arg per line
 *   /cache/recovery/log - OUTPUT - combined log file from recovery run(s)
 *
 * The arguments which may be supplied in the recovery.command file:
 *   --update_package=path - verify install an OTA package file
 *   --install_with_fuse - install the update package with FUSE. This allows installation of large
 *       packages on LP32 builds. Since the mmap will otherwise fail due to out of memory.
 *   --wipe_data - erase user data (and cache), then reboot
 *   --prompt_and_wipe_data - prompt the user that data is corrupt, with their consent erase user
 *       data (and cache), then reboot
 *   --wipe_cache - wipe cache (but not user data), then reboot
 *   --show_text - show the recovery text menu, used by some bootloader (e.g. http://b/36872519).
 *   --set_encrypted_filesystem=on|off - enables / diasables encrypted fs
 *   --just_exit - do nothing; exit and reboot
 *
 * After completing, we remove /cache/recovery/command and reboot.
 * Arguments may also be supplied in the bootloader control block (BCB).
 * These important scenarios must be safely restartable at any point:
 *
 * FACTORY RESET
 * 1. user selects "factory reset"
 * 2. main system writes "--wipe_data" to /cache/recovery/command
 * 3. main system reboots into recovery
 * 4. get_args() writes BCB with "boot-recovery" and "--wipe_data"
 *    -- after this, rebooting will restart the erase --
 * 5. erase_volume() reformats /data
 * 6. erase_volume() reformats /cache
 * 7. FinishRecovery() erases BCB
 *    -- after this, rebooting will restart the main system --
 * 8. main() calls reboot() to boot main system
 *
 * OTA INSTALL
 * 1. main system downloads OTA package to /cache/some-filename.zip
 * 2. main system writes "--update_package=/cache/some-filename.zip"
 * 3. main system reboots into recovery
 * 4. get_args() writes BCB with "boot-recovery" and "--update_package=..."
 *    -- after this, rebooting will attempt to reinstall the update --
 * 5. InstallPackage() attempts to install the update
 *    NOTE: the package install must itself be restartable from any point
 * 6. FinishRecovery() erases BCB
 *    -- after this, rebooting will (try to) restart the main system --
 * 7. ** if install failed **
 *    7a. PromptAndWait() shows an error icon and waits for the user
 *    7b. the user reboots (pulling the battery, etc) into the main system
 */

// Clear the recovery command and prepare to boot a (hopefully working) system,
// copy our log file to cache as well (for the system to read). This function is
// idempotent: call it as many times as you like.
static void FinishRecovery(RecoveryUI* ui) {
  std::string locale = ui->GetLocale();
  // Save the locale to cache, so if recovery is next started up without a '--locale' argument
  // (e.g., directly from the bootloader) it will use the last-known locale.
  if (!locale.empty() && HasCache()) {
    LOG(INFO) << "Saving locale \"" << locale << "\"";
    if (ensure_path_mounted(LOCALE_FILE) != 0) {
      LOG(ERROR) << "Failed to mount " << LOCALE_FILE;
    } else if (!android::base::WriteStringToFile(locale, LOCALE_FILE)) {
      PLOG(ERROR) << "Failed to save locale to " << LOCALE_FILE;
    }
  }

  copy_logs(save_current_log);
  custom_settings::SaveLogOnExit(ui);

  // Reset to normal system boot so recovery won't cycle indefinitely.
  std::string err;
  if (!clear_bootloader_message(&err)) {
    LOG(ERROR) << "Failed to clear BCB message: " << err;
  }

  // Remove the command file, so recovery won't repeat indefinitely.
  if (HasCache()) {
    if (ensure_path_mounted(COMMAND_FILE) != 0 || (unlink(COMMAND_FILE) && errno != ENOENT)) {
      LOG(WARNING) << "Can't unlink " << COMMAND_FILE;
    }
    // Automount keeps /cache mounted for the whole session.
    if (!custom_settings::Current().automount) ensure_path_unmounted(CACHE_ROOT);
  }

  sync();  // For good measure.
}

// A PC stream cannot resume across a reset. Consume the selected request before
// exposing sideload USB. ApplyFromAdb restores adb before returning, and the
// next menu can wait indefinitely at the storage unlock prompt.
static bool ConsumeSideloadRequest() {
  bootloader_message boot{};
  std::string err;
  if (!read_bootloader_message(&boot, &err)) {
    LOG(ERROR) << "Cannot inspect sideload boot request: " << err;
    return false;
  }
  if (boot.command[0] && strncmp(boot.command, "boot-recovery", sizeof(boot.command)) != 0) {
    LOG(ERROR) << "Unexpected boot command before sideload";
    return false;
  }
  if (HasCache() && (ensure_path_mounted(COMMAND_FILE) != 0 ||
                     (unlink(COMMAND_FILE) != 0 && errno != ENOENT))) {
    PLOG(ERROR) << "Cannot consume sideload command file";
    return false;
  }
  if ((boot.command[0] || boot.recovery[0]) && !clear_bootloader_message(&err)) {
    LOG(ERROR) << "Cannot clear sideload boot request: " << err;
    return false;
  }
  sync();
  if (!read_bootloader_message(&boot, &err) || boot.command[0] || boot.recovery[0]) {
    LOG(ERROR) << "Cannot verify sideload boot cleanup: " << err;
    return false;
  }
  LOG(INFO) << "K4 sideload request consumed";
  return true;
}

static bool yes_no(Device* device, const char* question1, const char* question2) {
  std::vector<std::string> headers{ question1, question2 };
  std::vector<std::string> items{ "No", "Yes" };

  size_t chosen_item = device->GetUI()->ShowMenu(
      headers, items, 0, true,
      std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2));
  return (chosen_item == 1);
}

bool ask_to_ab_reboot(Device* device) {
  device->GetUI()->SetProgressType(RecoveryUI::EMPTY);
  return yes_no(device, "To install additional packages, you need to reboot recovery first",
                "Do you want to reboot to recovery now?");
}

bool ask_to_continue_install(Device* device, const char* reason) {
  device->GetUI()->SetProgressType(RecoveryUI::EMPTY);
  // Verbs on the buttons, Cancel first and highlighted.
  std::vector<std::string> headers{ reason, "Install it only if you trust where it came from." };
  return device->GetUI()->ShowMenu(
             headers, { "Cancel", "Install anyway" }, 0, true,
             std::bind(&Device::HandleMenuKey, device, std::placeholders::_1,
                       std::placeholders::_2)) == 1;
}

// Every destructive action of the menus asks this, whatever the text
// visibility: HandleMenuKey ignores keys while text is hidden, so show it first.
static bool ConfirmDestructive(Device* device, const ui_strings::Confirm& c) {
  RecoveryUI* ui = device->GetUI();
  ui->ShowText(true);
  const size_t chosen = ui->ShowMenu(
      ui_strings::Headers(c), ui_strings::Items(c), 0, true,
      std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2));
  return chosen == ui_strings::kYes;
}

// The result of a wipe on its own page, not only a console line.
static void ShowWipeResult(Device* device, const ui_strings::Confirm& c, bool ok) {
  device->GetUI()->ShowMenu(
      { ok ? c.done : "It did not work. Open the console for details." }, { "OK" }, 0, true,
      std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2));
}

bool ask_to_cancel_ota(Device* device) {
  // clang-format off
  std::vector<std::string> headers{
    "Overwrite in-progress update?",
    "An update may already be in progress. If you proceed, "
    "the existing OS may no longer boot, and completing "
    "an update via ADB will be required."
  };
  std::vector<std::string> items{
    "No",
    "Continue",
  };
  // clang-format on
  size_t chosen_item = device->GetUI()->ShowMenu(
      headers, items, 0, true,
      std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2));
  return (chosen_item == 1);
}

// Screen lock prompt for a locked user 0 (data_decrypt.cpp); true when unlocked.
bool data_unlock_prompt(RecoveryUI* ui, bool wait_start) __attribute__((weak));
static bool DataLockGate(Device* device);
static bool DataIsEncrypted();
bool mount_data(std::string* why) __attribute__((weak));

// Internal storage (mounting /data for it), then every mountable volume such
// as the SD card or a USB stick, then the ramdisk root. Volumes this mounts are
// added to 'mounted' so the caller can release them.
static std::vector<custom_files::Place> StoragePlaces(std::vector<std::string>* mounted) {
  std::vector<custom_files::Place> places;
  // Encrypted /data is mounted by mount_data() only (automount or the Mount
  // page): a plain fs_mgr mount here fails, or races the start-up decrypt.
  if (!mount_data || !DataIsEncrypted()) ensure_path_mounted("/data");
  const auto internal = command_unlock::InternalStorage();
  if (command_unlock::InternalAvailable() && install_ux::StartDir({ internal }) == internal)
    places.push_back({ "Internal storage", internal });
  std::vector<VolumeInfo> volumes;
  VolumeManager::Instance()->getVolumeInfo(volumes);
  for (auto& vol : volumes) {
    if (!vol.mMountable || vol.mId == "emulated") continue;
    bool owned = false;
    if (!volume_use::Acquire(volume_use::MountedAt(vol.mPath),
                             [&] { return VolumeManager::Instance()->volumeMount(vol.mId); }, &owned))
      continue;
    if (owned) mounted->push_back(vol.mId);
    places.push_back({ vol.mLabel.empty() ? "SD card" : vol.mLabel, vol.mPath });
  }
  places.push_back({ "Root (/)", "/" });
  return places;
}

static void ReleaseVolumes(const std::vector<std::string>& mounted) {
  for (const auto& id : mounted) VolumeManager::Instance()->volumeUnmount(id);
}

static void BrowseFiles(Device* device) {
  std::vector<std::string> mounted;
  auto places = StoragePlaces(&mounted);
  CustomFiles(device, places.front().path, places);
  ReleaseVolumes(mounted);
}

// The folder the last package came from, so the next one is one tap away.
static std::string last_install_dir;

static InstallResult InstallLocal(Device* device) {
  auto ui = device->GetUI();
  if (!DataLockGate(device)) return INSTALL_NONE;
  std::vector<std::string> mounted;
  auto places = StoragePlaces(&mounted);
  std::vector<install_ux::Shortcut> shortcuts;
  for (const auto& p : places) shortcuts.push_back({ p.label, p.path });
  // Last folder used, else Download on internal storage, else internal storage.
  // A removed card or a locked user can leave a readable mount point behind.
  // Remember storage folders only while their shortcut is still available.
  if (command_unlock::NeedsUserStorage(last_install_dir) || last_install_dir.rfind("/storage/", 0) == 0) {
    if (std::none_of(places.begin(), places.end(), [&](const auto& place) {
          return last_install_dir == place.path || last_install_dir.rfind(place.path + "/", 0) == 0;
        }))
      last_install_dir.clear();
  }
  std::string start = install_ux::StartDir(
      { last_install_dir, install_ux::Join(places.front().path, "Download"), places.front().path });
  auto path = BrowseDirectory(start, device, ui, true, shortcuts);
  if (path.empty() || path == "@") {
    ReleaseVolumes(mounted);
    return INSTALL_NONE;
  }
  last_install_dir = install_ux::Parent(path);
  struct Release {
    std::vector<std::string>& ids;
    ~Release() { ReleaseVolumes(ids); }
  } release{ mounted };
  if (!android::base::EndsWithIgnoreCase(path, ".img")) {
    if (android::base::EndsWithIgnoreCase(path, ".map")) path = "@" + path;
    ui->Print("Installing. This cannot be cancelled. Do not power off.\n");
    return InstallWithFuseFromPath(path, device);
  }
  static const install_ux::ImageTarget kTargets[] = {
    { "Boot", "/dev/block/bootdevice/by-name/boot",
      "This replaces the kernel. If the image is wrong the system will not start until you "
      "flash a working boot image from here." },
    { "Recovery", "/dev/block/bootdevice/by-name/recovery",
      "This replaces this recovery. The new one starts the next time you boot into recovery; "
      "if it is broken you need download mode (Odin) to fix it." },
  };
  auto bind_keys =
      std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2);
  auto chosen = ui->ShowMenu({ "Flash image: choose the partition", path },
                             { "Cancel", "Boot", "Recovery" }, 0, true, bind_keys);
  if (chosen != 1 && chosen != 2) return INSTALL_NONE;
  const auto& image_target = kTargets[chosen - 1];
  const char* target = image_target.device;
  // Second confirm, Cancel highlighted: names the partition and what it costs.
  if (ui->ShowMenu(install_ux::ImageConfirmHeaders(path, image_target),
                   { "Cancel", std::string("Write to ") + image_target.label }, 0, true,
                   bind_keys) != 1)
    return INSTALL_NONE;
  android::base::unique_fd input(open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
  android::base::unique_fd output(open(target, O_RDWR | O_CLOEXEC));
  uint64_t capacity = 0;
  struct stat st{};
  if (input.get() < 0 || output.get() < 0 || fstat(output.get(), &st) || !S_ISBLK(st.st_mode) ||
      ioctl(output.get(), BLKGETSIZE64, &capacity)) {
    LOG(ERROR) << "Could not open " << path << " or the " << image_target.label << " partition.";
    return INSTALL_ERROR;
  }
  device->manual_install.Start();
  ui->SetEnableReboot(false);
  ui->Print("Writing %s. This cannot be cancelled. Do not power off.\n", image_target.label);
  ui->BeginOperation(RecoveryUI::OperationKind::kTask, image_target.label);
  ui->SetProgressType(RecoveryUI::DETERMINATE);
  ui->ShowProgress(1, 0);
  bool ok = custom::flash(input.get(), output.get(), capacity, [ui](float p) { ui->SetProgress(p); });
  ui->EndOperation(ok, ok ? "Image verified" : "Write failed");
  ui->SetProgressType(RecoveryUI::EMPTY);
  ui->SetEnableReboot(true);
  if (ok) {
    ui->Print("Image verified\n");
  } else {
    LOG(ERROR) << "Writing " << path << " to " << image_target.label
               << " failed. Check the partition before you reboot.";
    ui->Print("Image write failed. Check target before reboot.\n");
  }
  return ok ? INSTALL_SUCCESS : INSTALL_ERROR;
}

// Result page after an install: what happened in plain words, the installer's
// abort reason, then Reboot system / View log / Save log / Back. Returns true
// for Reboot system.
static bool ShowInstallResult(Device* device, bool ok, size_t log_start) {
  auto ui = device->GetUI();
  const std::string log = Paths::Get().temporary_log_file();
  // Only what this install wrote: older errors are not its reason.
  std::string text = install_ux::ReadAll(log);
  text = log_start < text.size() ? text.substr(log_start) : "";
  auto headers = install_ux::ResultHeaders(
      ok ? install_ux::Outcome::kSuccess : install_ux::Outcome::kFailed,
      ok ? "" : install_ux::AbortReason(text));
  std::string note;
  size_t selected = 0;
  for (;;) {
    auto shown = headers;
    if (!note.empty()) shown.push_back(note);
    size_t chosen = ui->ShowMenu(
        shown, install_ux::ResultItems(), selected, true,
        std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2));
    if (chosen == install_ux::kReboot) return true;
    if (chosen == install_ux::kViewLog) {
      ui->ShowFile(log);
    } else if (chosen == install_ux::kSaveLog) {
      if (!mount_data || !DataIsEncrypted()) ensure_path_mounted("/data");
      const auto dir = command_unlock::InternalStorage();
      std::string error;
      std::string saved =
          command_unlock::InternalAvailable() ? install_ux::SaveLog(log, dir, time(nullptr), &error) : "";
      if (saved.empty() && error.empty()) error = "Internal storage is not available";
      note = saved.empty() ? "Log not saved: " + error : "Log saved to " + saved;
    } else {
      return false;  // Back, home, or interrupted
    }
    selected = chosen;
  }
}

static InstallResult apply_update_menu(Device* device, Device::BuiltinAction* reboot_action){
  RecoveryUI* ui = device->GetUI();
  std::vector<std::string> headers{ "Apply update" };
  std::vector<std::string> items;

  const int item_sideload = 0;
  const int item_local = 1;
  const int item_virtiofs = 2;
  unsigned int non_storage_items;
  std::vector<VolumeInfo> volumes;

  InstallResult status = INSTALL_NONE;

  for (;;) {
    non_storage_items = 2;

    items.clear();
    items.push_back("ADB sideload");
    items.push_back("Browse ZIP or image");

    if (InitializeVirtiofs()) {
      non_storage_items++;
      items.push_back("Choose from virtiofs");
    }

    VolumeManager::Instance()->getVolumeInfo(volumes);
    for (auto vol = volumes.begin(); vol != volumes.end(); /* empty */) {
      if (!vol->mMountable) {
        vol = volumes.erase(vol);
        continue;
      }
      items.push_back("Choose from " + vol->mLabel);
      ++vol;
    }
    const size_t item_queue = items.size();
    items.push_back("Install queue (several zips)");

    int chosen = ui->ShowMenu(
      headers, items, 0, false,
      std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2),
      true /* refreshable */);
    if (chosen == Device::kRefresh) {
      continue;
    }
    if (chosen == Device::kGoBack) {
      break;
    }
    if (chosen == static_cast<size_t>(RecoveryUI::KeyError::INTERRUPTED)) {
      return INSTALL_KEY_INTERRUPTED;
    }

    if (chosen == item_sideload) {
      {
        custom_settings::AwakeWhileInstalling awake(ui);
        status = ApplyFromAdb(device, false /* rescue_mode */, reboot_action);
        custom_settings::KeepAdbSettingAfterSideload();
      }
      if (status == INSTALL_SUCCESS && custom_settings::RebootAfterSideload()) {
        *reboot_action = Device::REBOOT;
        status = INSTALL_REBOOT;
      }
    } else if (static_cast<size_t>(chosen) == item_queue) {
      status = install_queue::QueuePage(device);
    } else if (chosen == item_local) {
      status = InstallLocal(device);
    } else if (chosen == item_virtiofs && non_storage_items == 3) {
      status = ApplyFromVirtiofs(device);
    } else {
      if (chosen < non_storage_items || chosen >= items.size()) return INSTALL_NONE;
      status = ApplyFromStorage(device, volumes[chosen - non_storage_items]);
    }
    break;
  }
  return status;
}

static InstallResult prompt_and_wipe_data(Device* device) {
  // Reset to normal system boot so recovery won't cycle indefinitely.
  std::string err;
  if (!clear_bootloader_message(&err)) {
    LOG(ERROR) << "Failed to clear BCB message: " << err;
  }
  // Use a single string and let ScreenRecoveryUI handles the wrapping.
  std::vector<std::string> wipe_data_menu_headers{
    "Can't load Android system. Your data may be corrupt. "
    "If you continue to get this message, you may need to "
    "perform a factory data reset and erase all user data "
    "stored on this device.",
    "Reason: " + device->GetReason().value_or(""),
  };
  // clang-format off
  std::vector<std::string> wipe_data_menu_items {
    "Try again",
    "Factory data reset",
  };
  // clang-format on
  for (;;) {
    size_t chosen_item = device->GetUI()->ShowPromptWipeDataMenu(
        wipe_data_menu_headers, wipe_data_menu_items,
        std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2));
    // If ShowMenu() returned RecoveryUI::KeyError::INTERRUPTED, WaitKey() was interrupted.
    if (chosen_item == static_cast<size_t>(RecoveryUI::KeyError::INTERRUPTED)) {
      return INSTALL_KEY_INTERRUPTED;
    }
    if (chosen_item == Device::kGoBack) {
      return INSTALL_NONE;     // Go back, show menu
    }
    if (chosen_item == 0) {
      return INSTALL_SUCCESS;  // Just reboot, no wipe; not a failure, user asked for it
    }

    if (ConfirmDestructive(device, ui_strings::kFormatData)) {
      CHECK(device->GetReason().has_value());
      if (WipeData(device)) {
        return INSTALL_SUCCESS;
      } else {
        return INSTALL_ERROR;
      }
    }
  }
}

static void choose_recovery_file(Device* device) {
  std::vector<std::string> entries;
  if (HasCache()) {
    for (int i = 0; i < KEEP_LOG_COUNT; i++) {
      auto add_to_entries = [&](const char* filename) {
        std::string log_file(filename);
        if (i > 0) {
          log_file += "." + std::to_string(i);
        }

        if (ensure_path_mounted(log_file) == 0 && access(log_file.c_str(), R_OK) == 0) {
          entries.push_back(std::move(log_file));
        }
      };

      // Add LAST_LOG_FILE + LAST_LOG_FILE.x
      add_to_entries(LAST_LOG_FILE);

      // Add LAST_KMSG_FILE + LAST_KMSG_FILE.x
      add_to_entries(LAST_KMSG_FILE);
    }
  } else {
    // If cache partition is not found, view /tmp/recovery.log instead.
    if (access(Paths::Get().temporary_log_file().c_str(), R_OK) == -1) {
      return;
    } else {
      entries.push_back(Paths::Get().temporary_log_file());
    }
  }

  entries.push_back("Back");

  std::vector<std::string> headers{ "Select file to view" };

  size_t chosen_item = 0;
  while (true) {
    chosen_item = device->GetUI()->ShowMenu(
        headers, entries, chosen_item, true,
        std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2));

    // Handle WaitKey() interrupt.
    if (chosen_item == static_cast<size_t>(RecoveryUI::KeyError::INTERRUPTED)) {
      break;
    }
    if (chosen_item == Device::kGoHome || chosen_item == Device::kGoBack ||
        chosen_item == entries.size() - 1) {
      break;
    }

    device->GetUI()->ShowFile(entries[chosen_item]);
  }
}

static void run_graphics_test(RecoveryUI* ui) {
  // Switch to graphics screen.
  ui->ShowText(false);

  ui->SetProgressType(RecoveryUI::INDETERMINATE);
  ui->SetBackground(RecoveryUI::INSTALLING_UPDATE);
  sleep(1);

  ui->SetBackground(RecoveryUI::ERROR);
  sleep(1);

  ui->SetBackground(RecoveryUI::NO_COMMAND);
  sleep(1);

  ui->SetBackground(RecoveryUI::ERASING);
  sleep(1);

  // Calling SetBackground() after SetStage() to trigger a redraw.
  ui->SetStage(1, 3);
  ui->SetBackground(RecoveryUI::INSTALLING_UPDATE);
  sleep(1);
  ui->SetStage(2, 3);
  ui->SetBackground(RecoveryUI::INSTALLING_UPDATE);
  sleep(1);
  ui->SetStage(3, 3);
  ui->SetBackground(RecoveryUI::INSTALLING_UPDATE);
  sleep(1);

  ui->SetStage(-1, -1);
  ui->SetBackground(RecoveryUI::INSTALLING_UPDATE);

  ui->SetProgressType(RecoveryUI::DETERMINATE);
  ui->ShowProgress(1.0, 10.0);
  float fraction = 0.0;
  for (size_t i = 0; i < 100; ++i) {
    fraction += .01;
    ui->SetProgress(fraction);
    usleep(100000);
  }

  ui->ShowText(true);
}

static void WriteUpdateInProgress() {
  std::string err;
  if (!update_bootloader_message({ "--reason=update_in_progress" }, &err)) {
    LOG(ERROR) << "Failed to WriteUpdateInProgress: " << err;
  }
}

static bool AskToReboot(Device* device, Device::BuiltinAction chosen_action) {
  bool is_non_ab = android::base::GetProperty("ro.boot.slot_suffix", "").empty();
  bool is_virtual_ab = android::base::GetBoolProperty("ro.virtual_ab.enabled", false);
  if (!is_non_ab && !is_virtual_ab) {
    // Only prompt for non-A/B or Virtual A/B devices.
    return true;
  }

  std::string header_text;
  std::string item_text;
  switch (chosen_action) {
    case Device::REBOOT:
      header_text = "reboot";
      item_text = "Reboot system now";
      break;
    case Device::SHUTDOWN:
      header_text = "power off";
      item_text = "Power off";
      break;
    default:
      LOG(FATAL) << "Invalid chosen action " << chosen_action;
      break;
  }

  std::vector<std::string> headers{ "The last install failed.",
                                    "The phone may not start if you " + header_text + " now.",
                                    "Continue?" };
  std::vector<std::string> items{ "No", item_text };

  size_t chosen_item = device->GetUI()->ShowMenu(
      headers, items, 0, true /* menu_only */,
      std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2));

  return (chosen_item == 1);
}

// Shows the recovery UI and waits for user input. Returns one of the device builtin actions, such
// as REBOOT, SHUTDOWN, or REBOOT_BOOTLOADER. Returning NO_ACTION means to take the default, which
// is to reboot or shutdown depending on if the --shutdown_after flag was passed to recovery.
static void ShowMountPage(Device* device);
static void AutoRelease(bool wipe);
static void AutoRestore();

// The command gate and first menu share one automatic prompt per process.
static bool unlock_asked = false;

static Device::BuiltinAction PromptAndWait(Device* device, InstallResult status) {
  auto ui = device->GetUI();
  // Once per start: a phone with a screen lock asks for it before the menu.
  if (!unlock_asked && data_unlock_prompt) {
    unlock_asked = true;
    data_unlock_prompt(ui, true);
  }
  bool update_in_progress = (device->GetReason().value_or("") == "update_in_progress");
  // Set by Format system, cleared by a successful install: Reboot to System warns.
  bool system_formatted = false;
  for (;;) {
    FinishRecovery(ui);
    switch (status) {
      case INSTALL_SUCCESS:
      case INSTALL_NONE:
      case INSTALL_SKIPPED:
      case INSTALL_RETRY:
      case INSTALL_KEY_INTERRUPTED:
        ui->SetBackground(RecoveryUI::NO_COMMAND);
        break;

      case INSTALL_ERROR:
      case INSTALL_CORRUPT:
        ui->SetBackground(RecoveryUI::ERROR);
        break;

      case INSTALL_REBOOT:
      case INSTALL_REBOOT_RECOVERY:
        // All the reboots should have been handled prior to entering PromptAndWait() or immediately
        // after installing a package.
        LOG(FATAL) << "Invalid status code of INSTALL_REBOOT";
        break;
    }
    ui->SetProgressType(RecoveryUI::EMPTY);

change_menu:
    size_t chosen_item = ui->ShowMenu(
        device->GetMenuHeaders(), device->GetMenuItems(), 0, false,
        std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2));
    // Handle Interrupt key
    if (chosen_item == static_cast<size_t>(RecoveryUI::KeyError::INTERRUPTED)) {
      return Device::KEY_INTERRUPTED;
    }

    if (chosen_item == Device::kGoBack || chosen_item == Device::kGoHome) {
      device->GoHome();
      goto change_menu;
    }

    // Device-specific code may take some action here. It may return one of the core actions
    // handled in the switch statement below.
    Device::BuiltinAction chosen_action =
        (chosen_item == static_cast<size_t>(RecoveryUI::KeyError::TIMED_OUT))
            ? Device::REBOOT
            : device->InvokeMenuItem(chosen_item);

    // Install and wipe need the partitions that automount holds: let go of them
    // first and mount them again once the action returns here.
    const bool wipe = chosen_action == Device::WIPE_DATA || chosen_action == Device::WIPE_CACHE ||
                      chosen_action == Device::WIPE_SYSTEM;
    const bool install = chosen_action == Device::APPLY_UPDATE || chosen_action == Device::APPLY_ADB_SIDELOAD ||
                         chosen_action == Device::ENTER_RESCUE;
    struct Remount {
      bool on;
      ~Remount() { if (on) AutoRestore(); }
    } remount{ wipe || install };
    if (wipe || install) AutoRelease(wipe);

    switch (chosen_action) {
      case Device::BACKUP_IMAGE:
      case Device::RESTORE_IMAGE:
        CustomBackupSet(device, chosen_action == Device::RESTORE_IMAGE);
        break;
      case Device::BROWSE_FILES:
        if (DataLockGate(device)) BrowseFiles(device);
        break;
      case Device::SETTINGS:
        custom_settings::SettingsPage(device);
        break;
      case Device::TERMINAL:
        terminal::TerminalPage(device);
        break;
      case Device::MENU_REBOOT:
      case Device::MENU_BASE:
      case Device::MENU_WIPE:
      case Device::MENU_ADVANCED:
        goto change_menu;

      case Device::REBOOT_FROM_FASTBOOT:    // Can not happen
      case Device::SHUTDOWN_FROM_FASTBOOT:  // Can not happen
      case Device::NO_ACTION:
        break;

      case Device::ENTER_FASTBOOT:
      case Device::ENTER_RECOVERY:
      case Device::REBOOT_BOOTLOADER:
      case Device::REBOOT_FASTBOOT:
      case Device::REBOOT_RECOVERY:
      case Device::REBOOT_RESCUE:
        return chosen_action;

      case Device::REBOOT:
      case Device::SHUTDOWN:
        if (chosen_action == Device::REBOOT && system_formatted &&
            !ConfirmDestructive(device, ui_strings::kRebootNoSystem)) {
          break;
        }
        if (!ui->IsTextVisible()) {
          return chosen_action;
        }
        // okay to reboot; no need to ask.
        if (!update_in_progress) {
          return chosen_action;
        }
        // An update might have been failed. Ask if user really wants to reboot.
        if (AskToReboot(device, chosen_action)) {
          return chosen_action;
        }
        break;

      case Device::WIPE_DATA:
        save_current_log = true;
        if (ConfirmDestructive(device, ui_strings::kFormatData)) {
          ShowWipeResult(device, ui_strings::kFormatData, WipeData(device));
        }
        break;

      case Device::WIPE_CACHE:
        save_current_log = true;
        if (ConfirmDestructive(device, ui_strings::kWipeCache)) {
          ShowWipeResult(device, ui_strings::kWipeCache, WipeCache(ui, nullptr));
        }
        break;

      case Device::WIPE_SYSTEM:
        save_current_log = true;
        if (ConfirmDestructive(device, ui_strings::kFormatSystem)) {
          const bool ok = WipeSystem(ui, nullptr);
          if (ok) system_formatted = true;
          ShowWipeResult(device, ui_strings::kFormatSystem, ok);
        }
        break;

      case Device::APPLY_UPDATE:
      case Device::APPLY_ADB_SIDELOAD:
      case Device::ENTER_RESCUE: {
        save_current_log = true;
        // Browsing, cancelling and waiting for ADB must leave the boot target
        // alone. The first install or rescue wipe owns the restart marker.
        const auto mode = chosen_action == Device::ENTER_RESCUE ? ManualInstall::Mode::kOff
                                                               : ManualInstall::Mode::kAttended;
        ManualInstall::Selection selection(device->manual_install, mode, [&update_in_progress]() {
          update_in_progress = true;
          WriteUpdateInProgress();
        });

        Device::BuiltinAction reboot_action{};
        struct stat log_st{};
        const size_t log_start =
            stat(Paths::Get().temporary_log_file().c_str(), &log_st) == 0 ? log_st.st_size : 0;
        if (chosen_action == Device::ENTER_RESCUE) {
          // Switch to graphics screen.
          ui->ShowText(false);
          status = ApplyFromAdb(device, true /* rescue_mode */, &reboot_action);
          custom_settings::KeepAdbSettingAfterSideload();
        } else if (chosen_action == Device::APPLY_ADB_SIDELOAD) {
          {
            custom_settings::AwakeWhileInstalling awake(ui);
            status = ApplyFromAdb(device, false /* rescue_mode */, &reboot_action);
            custom_settings::KeepAdbSettingAfterSideload();
          }
          if (status == INSTALL_SUCCESS && custom_settings::RebootAfterSideload()) {
            reboot_action = Device::REBOOT;
            status = INSTALL_REBOOT;
          }
        } else if (chosen_action == Device::APPLY_UPDATE) {
          status = apply_update_menu(device, &reboot_action);
        }

        if (status == INSTALL_REBOOT) {
          return reboot_action;
        }
        if (status == INSTALL_NONE) {
          // Backed out of the install menu: nothing was installed, so no
          // "completed with status 3", no error screen, no aborted message.
          // Preserve any earlier failed install's warning.
          break;
        }
        if (status == INSTALL_REBOOT_RECOVERY) {
          return Device::REBOOT_RECOVERY;
        }

        LOG(INFO) << "Install completed with status " << status;
        if (status == INSTALL_SUCCESS) {
          update_in_progress = false;
          system_formatted = false;
          if (!ui->IsTextVisible()) {
            return Device::NO_ACTION;  // reboot if logs aren't visible
          }
        } else {
          ui->SetBackground(RecoveryUI::ERROR);
          ui->Print("Installation aborted.\n");
          copy_logs(save_current_log);
        }
        if (chosen_action != Device::ENTER_RESCUE && ui->IsTextVisible() &&
            ShowInstallResult(device, status == INSTALL_SUCCESS, log_start)) {
          return Device::REBOOT;
        }
        break;
      }

      case Device::VIEW_RECOVERY_LOGS:
        choose_recovery_file(device);
        break;

      case Device::ENABLE_ADB:
        android::base::SetProperty("ro.adb.secure.recovery", "0");
        android::base::SetProperty("ctl.restart", "adbd");
        device->RemoveMenuItemForAction(Device::ENABLE_ADB);
        device->GoHome();
        ui->Print("Enabled ADB.\n");
        break;

      case Device::RUN_GRAPHICS_TEST:
        run_graphics_test(ui);
        break;

      case Device::RUN_LOCALE_TEST: {
        ScreenRecoveryUI* screen_ui = static_cast<ScreenRecoveryUI*>(ui);
        screen_ui->CheckBackgroundTextImages();
        break;
      }

      case Device::MOUNT_SYSTEM:
        ShowMountPage(device);
        break;

      case Device::KEY_INTERRUPTED:
        return Device::KEY_INTERRUPTED;
    }
  }
}

// Mount page: one row per partition with its state; selecting a row toggles it.
// Stays open until back. Firmware partitions go under /mnt so the recovery's own
// /vendor and /odm stay untouched; efs is only ever mounted read-only.
static bool IsMountedAt(const std::string& mount_point) {
  std::string mounts;
  if (!android::base::ReadFileToString("/proc/self/mounts", &mounts)) return false;
  for (const auto& line : android::base::Split(mounts, "\n")) {
    auto fields = android::base::Split(line, " ");
    if (fields.size() > 1 && fields[1] == mount_point) return true;
  }
  return false;
}

struct MountRow {
  std::string name, mount_point, source;  // source: fstab path, "@efs" or "@vol:<id>"
};

static std::vector<MountRow> MountRows() {
  std::vector<MountRow> rows{
    { "System", "/mnt/system", android::fs_mgr::GetSystemRoot() },
    { "Vendor", "/mnt/vendor", "/vendor" },
    { "Product", "/mnt/product", "/product" },
    { "ODM", "/mnt/odm", "/odm" },
    { "Data", "/data", "/data" },
  };
  if (HasCache()) rows.push_back({ "Cache", "/cache", "/cache" });
  rows.push_back({ "Metadata", "/metadata", "/metadata" });
  std::vector<VolumeInfo> volumes;
  VolumeManager::Instance()->getVolumeInfo(volumes);
  for (const auto& vol : volumes) {
    if (vol.mMountable) rows.push_back({ vol.mLabel.empty() ? "SD card" : vol.mLabel, vol.mPath, "@vol:" + vol.mId });
  }
  rows.push_back({ "EFS (read-only)", "/mnt/efs", "@efs" });
  return rows;
}

// /data with FBE/metadata decryption comes from the data-decrypt branch; until it
// is linked in, /data mounts plainly (works only when it is not encrypted).
bool mount_data(std::string* why) __attribute__((weak));

// Before a page that reads /data: while user 0 is locked, say so and offer
// the unlock. Returns false when the user goes back.
static bool DataLockGate(Device* device) {
  if (!DataLocked()) return true;
  auto ui = device->GetUI();
  for (;;) {
    const size_t chosen = ui->ShowMenu(
        { kDataLockedText, "Files in /data cannot be read until the screen lock is given." },
        { "Unlock data", "Continue (data stays locked)", "Back" }, 0, true,
        std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2));
    if (chosen == 0 && data_unlock_prompt) {
      if (data_unlock_prompt(ui, false) || !DataLocked()) return true;
      continue;
    }
    return chosen == 1;
  }
}

// Mounts one row; firmware partitions read-only under /mnt, efs read-only.
// |err| (optional) gets errno of a direct mount()/umount() only (mount_status.h).
static bool MountOne(const MountRow& row, std::string* why, int* err = nullptr) {
  if (row.mount_point == "/data" && mount_data) {
    const bool ok = mount_data(why);
    // The phone's time offset and zone are in device-encrypted /data.
    if (ok) custom_settings::SyncClock("data mounted");
    return ok;
  }
  if (row.source == "@efs") {
    mkdir(row.mount_point.c_str(), 0700);
    const bool ok = mount("/dev/block/bootdevice/by-name/efs", row.mount_point.c_str(), "ext4",
                          MS_RDONLY | MS_NOATIME | MS_NODEV | MS_NOSUID | MS_NOEXEC, nullptr) == 0;
    if (!ok && err) *err = errno;
    return ok;
  }
  if (android::base::StartsWith(row.source, "@vol:")) {
    return VolumeManager::Instance()->volumeMount(row.source.substr(5));
  }
  if (row.mount_point.rfind("/mnt/", 0) == 0 && !logical_partitions_mapped() && !CreateSnapshotPartitions()) {
    if (why) *why = "snapshot partitions could not be set up";
    return false;
  }
  mkdir(row.mount_point.c_str(), 0755);
  if ((row.mount_point == row.source ? ensure_path_mounted(row.source)
                                     : ensure_path_mounted_at(row.source, row.mount_point)) == 0)
    return true;
  // Logical partitions whose fstab type is wrong (ext4 listed, erofs shipped):
  // mount the mapper node read-only with whichever type the kernel accepts.
  Volume* v = row.mount_point.rfind("/mnt/", 0) == 0 ? volume_for_mount_point(row.source) : nullptr;
  if (v == nullptr || !v->fs_mgr_flags.logical) return false;
  const std::string dev = LogicalDevicePath(v->blk_device);
  const std::string type = MountLogicalReadOnly(
      dev, row.mount_point, LogicalMountTypes("", { v->fs_type }),
      [](const std::string& d, const std::string& mp, const std::string& t) {
        return mount(d.c_str(), mp.c_str(), t.c_str(), MS_RDONLY | MS_NODEV | MS_NOSUID, nullptr) == 0;
      });
  if (type.empty()) {
    if (err) *err = errno;
    return false;
  }
  LOG(INFO) << "Mounted " << dev << " at " << row.mount_point << " read-only as " << type;
  return true;
}

static bool UnmountOne(const MountRow& row, int* err = nullptr) {
  if (android::base::StartsWith(row.source, "@vol:")) return VolumeManager::Instance()->volumeUnmount(row.source.substr(5));
  const bool ok = umount(row.mount_point.c_str()) == 0;
  if (!ok && err) *err = errno;
  return ok;
}

static std::mutex g_mount_mu;
static bool g_mounts_released = false;

static void ShowMountPage(Device* device) {
  RecoveryUI* ui = device->GetUI();
  using Row = MountRow;
  std::string status = "Select a partition to mount or unmount it";
  size_t selected = 0;
  for (;;) {
    std::vector<Row> rows = MountRows();

    std::vector<std::string> items;
    int mounted = 0;
    for (const auto& row : rows) {
      bool on = IsMountedAt(row.mount_point);
      mounted += on;
      std::string name = row.name;
      name.resize(std::max<size_t>(name.size(), 16), ' ');
      items.push_back(std::string(on ? "[ON]  " : "[  ]  ") + name + row.mount_point);
    }
    std::vector<std::string> headers{
      "Mount  -  " + std::to_string(mounted) + " of " + std::to_string(rows.size()) + " mounted",
      status,
    };
    size_t chosen = ui->ShowMenu(
        headers, items, std::min(selected, items.size() - 1), true,
        std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2));
    if (chosen == static_cast<size_t>(RecoveryUI::KeyError::INTERRUPTED) ||
        chosen == static_cast<size_t>(RecoveryUI::KeyError::TIMED_OUT) || chosen >= rows.size())
      return;
    selected = chosen;
    const Row& row = rows[chosen];
    const bool on = IsMountedAt(row.mount_point);
    // Locked user 0: the Data row asks for the screen lock instead of unmounting.
    if (row.mount_point == "/data" && on && DataLocked() && data_unlock_prompt) {
      status = data_unlock_prompt(ui, false) ? "Data unlocked" : kDataLockedText;
      // Still locked: the page header says so while it is true; a console line
      // would stay after a later unlock (ui_text.h).
      if (status != kDataLockedText) ui->Print("%s\n", status.c_str());
      else LOG(INFO) << status;
      continue;
    }
    std::string why;
    int err = 0;  // errno of a direct mount()/umount() only (mount_status.h)
    const bool vol = android::base::StartsWith(row.source, "@vol:");
    // The start-up automount may still be mounting (the /data step takes
    // seconds): never run a second mount of the same partition beside it.
    std::unique_lock<std::mutex> lk(g_mount_mu, std::try_to_lock);
    if (!lk.owns_lock()) {
      status = "Mount at start is still running: try again in a moment";
      continue;
    }
    errno = 0;
    const bool ok = on ? UnmountOne(row) : MountOne(row, &why);
    if (!ok && !vol && (on || row.source == "@efs")) err = errno;
    lk.unlock();
    status = why.empty() ? MountStatusText(ok, on, row.mount_point, err)
                         : "Could not mount " + row.mount_point + ": " + why;
    if (ok && !on && row.mount_point == "/data" && DataLocked() && data_unlock_prompt)
      status = data_unlock_prompt(ui, false) ? "Data mounted and unlocked" : kDataLockedText;
    if (status != kDataLockedText) ui->Print("%s\n", status.c_str());
    else LOG(INFO) << status;
  }
}

// Automount at start (Settings > Mount at start). Never efs/persist/modem,
// never formats; firmware partitions read-only under /mnt. Progress goes to
// /tmp/automount.status, which the startup step of the Activity panel shows.
// g_mount_mu covers this and AutoRelease; g_mounts_released (under it) holds
// back a late automount thread while an install or wipe has the partitions.

// fstab asks for file or metadata encryption on /data.
static bool DataIsEncrypted() {
  std::string fstab;
  android::base::ReadFileToString("/etc/recovery.fstab", &fstab);
  for (const auto& line : android::base::Split(fstab, "\n")) {
    auto f = android::base::Tokenize(line, " \t");
    if (f.size() >= 5 && f[1] == "/data")
      return f[4].find("fileencryption=") != std::string::npos || f[4].find("metadata_encryption") != std::string::npos ||
             !android::base::GetProperty("ro.crypto.volume.metadata.method", "").empty();
  }
  return false;
}
constexpr const char* kAutoStatus = "/tmp/automount.status";

static void AutoMountAll() {
  std::lock_guard<std::mutex> lg(g_mount_mu);
  // An automount thread that got the lock only after an install or wipe took
  // the partitions: AutoRestore mounts them again when that is over.
  if (g_mounts_released) return;
  // A card is found by the volume manager shortly after start.
  for (int i = 0; i < 6; ++i) {
    std::vector<VolumeInfo> volumes;
    VolumeManager::Instance()->getVolumeInfo(volumes);
    if (!volumes.empty()) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
  }
  int mounted = 0;
  std::string missing;
  for (const auto& row : MountRows()) {
    if (row.source == "@efs") continue;
    // Encrypted /data needs the decrypting mount_data(); a plain mount attempt
    // only fills the page with fs_mgr errors.
    if (row.mount_point == "/data" && !mount_data && DataIsEncrypted()) {
      missing += (missing.empty() ? "" : ", ") + row.name;
      continue;
    }
    if (!IsMountedAt(row.mount_point)) {
      android::base::WriteStringToFile("run:Mounting " + row.name + "...\n", kAutoStatus);
      std::string why;
      if (!MountOne(row, &why)) {
        LOG(INFO) << "Automount: " << row.mount_point << " not mounted" << (why.empty() ? "" : ": " + why);
        missing += (missing.empty() ? "" : ", ") + row.name;
        continue;
      }
      LOG(INFO) << "Automount: mounted " << row.mount_point;
    }
    ++mounted;
  }
  if (!missing.empty()) LOG(INFO) << "Automount: not mounted: " << missing;
  // Partitions that did not mount are in the log (and on the Mount page); the startup line stays short.
  android::base::WriteStringToFile("done:" + std::to_string(mounted) + " partitions mounted\n", kAutoStatus);
}

static void AutoRelease(bool wipe) {
  std::lock_guard<std::mutex> lg(g_mount_mu);
  g_mounts_released = true;
  for (const auto& row : MountRows()) {
    const bool firmware = row.mount_point.rfind("/mnt/", 0) == 0 && row.source != "@efs";
    const bool wiped = wipe && (row.mount_point == "/data" || row.mount_point == "/cache" ||
                                row.mount_point == "/metadata");
    if ((firmware || wiped) && IsMountedAt(row.mount_point)) {
      if (UnmountOne(row)) LOG(INFO) << "Released " << row.mount_point;
      else PLOG(WARNING) << "Could not release " << row.mount_point;
    }
  }
}

static void AutoRestore() {
  {
    std::lock_guard<std::mutex> lg(g_mount_mu);
    g_mounts_released = false;
  }
  if (custom_settings::Current().automount) AutoMountAll();
}

static void print_property(const char* key, const char* name, void* /* cookie */) {
  printf("%s=%s\n", key, name);
}

static bool IsBatteryOk(int* required_battery_level) {
  // GmsCore enters recovery mode to install package when having enough battery percentage.
  // Normally, the threshold is 40% without charger and 20% with charger. So we check the battery
  // level against a slightly lower limit.
  constexpr int BATTERY_OK_PERCENTAGE = 20;
  constexpr int BATTERY_WITH_CHARGER_OK_PERCENTAGE = 15;

  auto battery_info = GetBatteryInfo();
  *required_battery_level =
      battery_info.charging ? BATTERY_WITH_CHARGER_OK_PERCENTAGE : BATTERY_OK_PERCENTAGE;
  return battery_info.capacity >= *required_battery_level;
}

// Set the retry count to |retry_count| in BCB.
static void set_retry_bootloader_message(int retry_count, const std::vector<std::string>& args) {
  std::vector<std::string> options;
  for (const auto& arg : args) {
    if (!android::base::StartsWith(arg, "--retry_count")) {
      options.push_back(arg);
    }
  }

  // Update the retry counter in BCB.
  options.push_back(android::base::StringPrintf("--retry_count=%d", retry_count));
  std::string err;
  if (!update_bootloader_message(options, &err)) {
    LOG(ERROR) << err;
  }
}

static bool bootreason_in_blocklist() {
  std::string bootreason = android::base::GetProperty("ro.boot.bootreason", "");
  if (!bootreason.empty()) {
    // More bootreasons can be found in "system/core/bootstat/bootstat.cpp".
    static const std::vector<std::string> kBootreasonBlocklist{
      "kernel_panic",
      "Panic",
    };
    for (const auto& str : kBootreasonBlocklist) {
      if (android::base::EqualsIgnoreCase(str, bootreason)) return true;
    }
  }
  return false;
}

static void log_failure_code(ErrorCode code, const std::string& update_package) {
  std::vector<std::string> log_buffer = {
    update_package,
    "0",  // install result
    "error: " + std::to_string(code),
  };
  std::string log_content = android::base::Join(log_buffer, "\n");
  const std::string& install_file = Paths::Get().temporary_install_file();
  if (!android::base::WriteStringToFile(log_content, install_file)) {
    PLOG(ERROR) << "Failed to write " << install_file;
  }

  // Also write the info into last_log.
  LOG(INFO) << log_content;
}

Device::BuiltinAction start_recovery(Device* device, const std::vector<std::string>& args) {
  static constexpr struct option OPTIONS[] = {
    { "fastboot", no_argument, nullptr, 0 },
    { "install_with_fuse", no_argument, nullptr, 0 },
    { "just_exit", no_argument, nullptr, 'x' },
    { "locale", required_argument, nullptr, 0 },
    { "prompt_and_wipe_data", no_argument, nullptr, 0 },
    { "reason", required_argument, nullptr, 0 },
    { "rescue", no_argument, nullptr, 0 },
    { "retry_count", required_argument, nullptr, 0 },
    { "security", no_argument, nullptr, 0 },
    { "show_text", no_argument, nullptr, 't' },
    { "shutdown_after", no_argument, nullptr, 0 },
    { "sideload", no_argument, nullptr, 0 },
    { "sideload_auto_reboot", no_argument, nullptr, 0 },
    { "update_package", required_argument, nullptr, 0 },
    { "wipe_ab", no_argument, nullptr, 0 },
    { "wipe_cache", no_argument, nullptr, 0 },
    { "wipe_data", no_argument, nullptr, 0 },
    { "keep_memtag_mode", no_argument, nullptr, 0 },
    { "wipe_package_size", required_argument, nullptr, 0 },
    { "reformat_data", required_argument, nullptr, 0 },
    { nullptr, 0, nullptr, 0 },
  };

  const char* update_package = nullptr;
  bool install_with_fuse = false;  // memory map the update package by default.
  bool should_wipe_data = false;
  bool should_prompt_and_wipe_data = false;
  bool should_keep_memtag_mode = false;
  bool should_wipe_cache = false;
  bool should_wipe_ab = false;
  size_t wipe_package_size = 0;
  bool sideload = false;
  bool sideload_auto_reboot = false;
  bool rescue = false;
  bool just_exit = false;
  bool shutdown_after = false;
  int retry_count = 0;
  bool security_update = false;
  std::string locale;

  auto args_to_parse = StringVectorToNullTerminatedArray(args);

  int arg = 0;
  int option_index = 0;
  std::string data_fstype;
  // Parse everything before the last element (which must be a nullptr). getopt_long(3) expects a
  // null-terminated char* array, but without counting null as an arg (i.e. argv[argc] should be
  // nullptr).
  while ((arg = getopt_long(args_to_parse.size() - 1, args_to_parse.data(), "", OPTIONS,
                            &option_index)) != -1) {
    switch (arg) {
      case 't':
        // Handled in recovery_main.cpp
        break;
      case 'x':
        just_exit = true;
        break;
      case 0: {
        std::string option = OPTIONS[option_index].name;
        if (option == "install_with_fuse") {
          install_with_fuse = true;
        } else if (option == "locale" || option == "fastboot" || option == "reason") {
          // Handled in recovery_main.cpp
        } else if (option == "prompt_and_wipe_data") {
          should_prompt_and_wipe_data = true;
        } else if (option == "rescue") {
          rescue = true;
        } else if (option == "retry_count") {
          android::base::ParseInt(optarg, &retry_count, 0);
        } else if (option == "security") {
          security_update = true;
        } else if (option == "sideload") {
          sideload = true;
        } else if (option == "sideload_auto_reboot") {
          sideload = true;
          sideload_auto_reboot = true;
        } else if (option == "shutdown_after") {
          shutdown_after = true;
        } else if (option == "update_package") {
          // One resolver for the unlock gate and the installer (command_unlock.h).
          static std::string resolved;
          resolved = command_unlock::Resolve(optarg);
          if (resolved != optarg) LOG(INFO) << "Package " << optarg << " is " << resolved << " in recovery";
          update_package = resolved.c_str();
        } else if (option == "wipe_ab") {
          should_wipe_ab = true;
        } else if (option == "wipe_cache") {
          should_wipe_cache = true;
        } else if (option == "wipe_data") {
          should_wipe_data = true;
        } else if (option == "wipe_package_size") {
          android::base::ParseUint(optarg, &wipe_package_size);
        } else if (option == "reformat_data") {
          data_fstype = optarg;
        } else if (option == "keep_memtag_mode") {
          should_keep_memtag_mode = true;
        }
        break;
      }
      case '?':
        LOG(ERROR) << "Invalid command argument";
        continue;
    }
  }
  optind = 1;

  printf("stage is [%s]\n", device->GetStage().value_or("").c_str());
  printf("reason is [%s]\n", device->GetReason().value_or("").c_str());

  auto ui = device->GetUI();
  custom_settings::ApplyAtStart(ui);

  VolumeClient* volclient = new VolumeClient(device);
  VolumeManager* volmgr = VolumeManager::Instance();
  if (!volmgr->start(volclient)) {
    printf("Failed to start volume manager\n");
  }
  // Commands that install or wipe start right away: they get the partitions
  // unmounted, and the menu mounts them once they are done.
  bool automount_started = false;
  if (custom_settings::Current().automount && update_package == nullptr && !should_wipe_data &&
      !should_prompt_and_wipe_data && !should_wipe_cache && !should_wipe_ab && !sideload && !rescue) {
    android::base::WriteStringToFile("run:Mounting...\n", kAutoStatus);
    automount_started = true;
    std::thread(AutoMountAll).detach();
  }

  // Set background string to "installing security update" for security update,
  // otherwise set it to "installing system update".
  ui->SetSystemUpdateText(security_update);

  int st_cur = 0, st_max = 0;
  if (!device->GetStage().has_value() &&
      sscanf(device->GetStage().value().c_str(), "%d/%d", &st_cur, &st_max) == 2) {
    ui->SetStage(st_cur, st_max);
  }

  // Extract the YYYYMMDD / YYYYMMDD_HHMMSS timestamp from the full version string.
  // Assume the first instance of "-[0-9]{8}-", or "-[0-9]{8}_[0-9]{6}-" in case
  // LINEAGE_VERSION_APPEND_TIME_OF_DAY is set to true has the desired date.
  std::string ver = android::base::GetProperty("ro.lineage.version", "");
  std::smatch ver_date_match;
  std::regex_search(ver, ver_date_match, std::regex("-(\\d{8}(_\\d{6})?)-"));
  std::string ver_date = ver_date_match.str(1);  // Empty if no match.

  std::vector<std::string> title_lines = {
    "Version " + android::base::GetProperty("ro.lineage.build.version", "(unknown)") +
        " (" + ver_date + ")",
  };
  title_lines.push_back("Product name - " + android::base::GetProperty("ro.product.device", ""));
  if (android::base::GetBoolProperty("ro.build.ab_update", false)) {
    std::string slot = android::base::GetProperty("ro.boot.slot_suffix", "");
    if (android::base::StartsWith(slot, "_")) slot.erase(0, 1);
    title_lines.push_back("Active slot: " + slot);
  }
  ui->SetTitle(title_lines);

  ui->ResetKeyInterruptStatus();
  device->StartRecovery();

  printf("Command:");
  for (const auto& arg : args) {
    printf(" \"%s\"", arg.c_str());
  }
  printf("\n\n");

  property_list(print_property, nullptr);
  printf("\n");

  InstallResult status = INSTALL_SUCCESS;
  // next_action indicates the next target to reboot into upon finishing the install. It could be
  // overridden to a different reboot target per user request.
  Device::BuiltinAction next_action = shutdown_after ? Device::SHUTDOWN : Device::REBOOT;

  if (update_package != nullptr) {
    // It's not entirely true that we will modify the flash. But we want
    // to log the update attempt since update_package is non-NULL.
    save_current_log = true;

    if (int required_battery_level = 0; retry_count == 0 && !IsBatteryOk(&required_battery_level)) {
      ui->Print("battery capacity is not enough for installing package: %d%% needed\n",
                required_battery_level);
      // Log the error code to last_install when installation skips due to low battery.
      log_failure_code(kLowBattery, update_package);
      status = INSTALL_SKIPPED;
    } else if (retry_count == 0 && bootreason_in_blocklist()) {
      // Skip update-on-reboot when bootreason is kernel_panic or similar
      ui->Print("bootreason is in the blocklist; skip OTA installation\n");
      log_failure_code(kBootreasonInBlocklist, update_package);
      status = INSTALL_SKIPPED;
    } else {
      // It's a fresh update. Initialize the retry_count in the BCB to 1; therefore we can later
      // identify the interrupted update due to unexpected reboots.
      if (retry_count == 0) {
        set_retry_bootloader_message(retry_count + 1, args);
      }

      // A package on encrypted /data needs the decrypting mount first: SetupPackageMount's plain
      // fs_mgr mount of userdata fails ("Invalid f2fs superblock") and the install aborts (9.3.229).
      // A package in user 0's storage also needs the screen lock: ask for it (command_unlock.h).
      command_unlock::Hooks hooks;
      if (mount_data) {
        hooks.mount = [](std::string* why) {
          if (!mount_data(why)) LOG(ERROR) << "Could not unlock /data for the package: " << *why;
          return true;
        };
      }
      hooks.locked = [] { return DataLocked(); };
      if (data_unlock_prompt) {
        hooks.prompt = [ui] {
          unlock_asked = true;
          ui->CommandInstallPreview(true);
          ui->ShowText(true);
          LOG(INFO) << "Package is on locked internal storage: asking for the screen lock";
          return data_unlock_prompt(ui, false);
        };
        hooks.say = [ui](const std::string& line) { ui->Print("%s\n", line.c_str()); };
      }
      std::string gate_message;
      bool should_use_fuse = false;
      if (command_unlock::Prepare(update_package, hooks, &gate_message) ==
          command_unlock::Gate::kSkipped) {
        LOG(ERROR) << "Install of " << update_package << " skipped: user 0 storage locked";
        ui->Print("%s\n", gate_message.c_str());
        status = INSTALL_ERROR;
      } else if (!SetupPackageMount(update_package, &should_use_fuse)) {
        LOG(INFO) << "Failed to set up the package access, skipping installation";
        status = INSTALL_ERROR;
      } else if (install_with_fuse || should_use_fuse) {
        LOG(INFO) << "Installing package " << update_package << " with fuse";
        status = InstallWithFuseFromPath(update_package, device);
      } else if (auto memory_package = Package::CreateMemoryPackage(
                     update_package,
                     std::bind(&RecoveryUI::SetProgress, ui, std::placeholders::_1));
                 memory_package != nullptr) {
        status = InstallPackage(memory_package.get(), update_package, should_wipe_cache,
                                retry_count, device);
      } else {
        // We may fail to memory map the package on 32 bit builds for packages with 2GiB+ size.
        // In such cases, we will try to install the package with fuse. This is not the default
        // installation method because it introduces a layer of indirection from the kernel space.
        LOG(WARNING) << "Failed to memory map package " << update_package
                     << "; falling back to install with fuse";
        status = InstallWithFuseFromPath(update_package, device);
      }
      if (status != INSTALL_SUCCESS) {
        ui->Print("Installation aborted.\n");

        // When I/O error or bspatch/imgpatch error happens, reboot and retry installation
        // RETRY_LIMIT times before we abandon this OTA update.
        static constexpr int RETRY_LIMIT = 4;
        if (status == INSTALL_RETRY && retry_count < RETRY_LIMIT) {
          copy_logs(save_current_log);
          retry_count += 1;
          set_retry_bootloader_message(retry_count, args);
          // Print retry count on screen.
          ui->Print("Retry attempt %d\n", retry_count);

          // Reboot back into recovery to retry the update.
          Reboot("recovery");
        }
      }
    }
    // Any failed or skipped command-file install (lock skipped, low battery,
    // bad package) stays in recovery with the error on screen: the menu waits.
    // A success reboots: the unlock prompt left the text screen on, which
    // otherwise keeps the menu up (command_unlock::ShowMenuAfter).
    ui->CommandInstallPreview(false);
    ui->ShowText(command_unlock::ShowMenuAfter(status == INSTALL_SUCCESS) &&
                 command_unlock::StayAfterFailure(false));
  } else if (should_wipe_data) {
    save_current_log = true;
    CHECK(device->GetReason().has_value());
    if (!WipeData(device, should_keep_memtag_mode, data_fstype)) {
      status = INSTALL_ERROR;
    }
  } else if (should_prompt_and_wipe_data) {
    // Trigger the logging to capture the cause, even if user chooses to not wipe data.
    save_current_log = true;

    ui->ShowText(true);
    ui->SetBackground(RecoveryUI::ERROR);
    status = prompt_and_wipe_data(device);
    if (status == INSTALL_SUCCESS) {
      ui->ShowText(false);
    }
  } else if (should_wipe_cache) {
    save_current_log = true;
    if (!WipeCache(ui, nullptr, data_fstype)) {
      status = INSTALL_ERROR;
    }
  } else if (should_wipe_ab) {
    if (!WipeAbDevice(device, wipe_package_size)) {
      status = INSTALL_ERROR;
    }
  } else if (sideload && !ConsumeSideloadRequest()) {
    ui->ShowText(true);
    ui->Print("Cannot clear sideload request. Transfer stopped.\n");
    status = INSTALL_ERROR;
  } else if (sideload) {
    // 'adb reboot sideload' acts the same as user presses key combinations to enter the sideload
    // mode. When 'sideload-auto-reboot' is used, text display will NOT be turned on by default. And
    // it will reboot after sideload finishes even if there are errors. This is to enable automated
    // testing.
    save_current_log = true;
    if (!sideload_auto_reboot) {
      ui->ShowText(true);
    }
    ui->SetSideloadAutoReboot(sideload_auto_reboot);
    // ROM packages need /data (E3010): unlock and mount it first, never format.
    if (mount_data) {
      std::string why;
      if (!mount_data(&why)) LOG(WARNING) << "/data not mounted before sideload: " << why;
      else if (!why.empty()) LOG(WARNING) << "/data mounted before sideload: " << why;
    }
    {
      // Started by the PC: nobody answers a prompt, see ManualInstall.
      ManualInstall::Selection selection(device->manual_install,
                                         ManualInstall::Mode::kUnattended);
      status = ApplyFromAdb(device, false /* rescue_mode */, &next_action);
      custom_settings::KeepAdbSettingAfterSideload();
    }
    ui->Print("\nInstall from ADB complete (status: %d).\n", status);
    if (sideload_auto_reboot) {
      status = INSTALL_REBOOT;
      ui->Print("Rebooting automatically.\n");
    }
  } else if (rescue) {
    save_current_log = true;
    status = ApplyFromAdb(device, true /* rescue_mode */, &next_action);
    custom_settings::KeepAdbSettingAfterSideload();
    ui->Print("\nInstall from ADB complete (status: %d).\n", status);
  } else if (!just_exit) {
    // Always show menu if no command is specified.
    // Note that this should be called before setting the background to avoid
    // flickering the background image.
    ui->ShowText(true);
    status = INSTALL_NONE;  // No command specified
    ui->SetBackground(RecoveryUI::NO_COMMAND);
  }

  if (status == INSTALL_ERROR || status == INSTALL_CORRUPT) {
    ui->SetBackground(RecoveryUI::ERROR);
    if (!ui->IsTextVisible()) {
      sleep(5);
    }
  }

  // Determine the next action.
  //  - If the state is INSTALL_REBOOT, device will reboot into the target as specified in
  //    `next_action`.
  //  - If the state is INSTALL_REBOOT_RECOVERY, device will reboot into recovery.
  //  - If the recovery menu is visible, prompt and wait for commands.
  //  - If the state is INSTALL_NONE, wait for commands (e.g. in user build, one manually boots
  //    into recovery to sideload a package or to wipe the device).
  //  - In all other cases, reboot the device. Therefore, normal users will observe the device
  //    rebooting a) immediately upon successful finish (INSTALL_SUCCESS); or b) an "error" screen
  //    for 5s followed by an automatic reboot.
  if (status == INSTALL_REBOOT_RECOVERY) {
    next_action = Device::REBOOT_RECOVERY;
  } else if (status != INSTALL_REBOOT) {
    if (status == INSTALL_NONE || ui->IsTextVisible()) {
      if (custom_settings::Current().automount && !automount_started) std::thread(AutoMountAll).detach();
      auto temp = PromptAndWait(device, status);
      if (temp != Device::NO_ACTION) {
        next_action = temp;
      }
    }
  }

  // Save logs and clean up before rebooting or shutting down.
  FinishRecovery(ui);
  // Read back after upstream cleanup. A stuck command would immediately re-enter recovery.
  while (next_action == Device::REBOOT) {
    bootloader_message boot{};
    std::string err;
    if (read_bootloader_message(&boot, &err) &&
        strncmp(boot.command, "boot-recovery", sizeof(boot.command)) != 0) break;
    LOG(ERROR) << "Cannot verify normal boot: " << err;
    ui->ShowText(true);
    auto choice = ui->ShowMenu(
        { "System boot blocked", "Recovery flag still set or unreadable" },
        { "Retry cleanup", "Power off" }, 0, true,
        std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2));
    if (choice != 0) next_action = Device::SHUTDOWN;
    else FinishRecovery(ui);
  }

  volmgr->unmountAll();
  volmgr->stop();
  delete volclient;

  sync();

  return next_action;
}
