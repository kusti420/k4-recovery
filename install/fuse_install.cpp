/*
 * Copyright (C) 2019 The Android Open Source Project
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

#include "install/fuse_install.h"

#include <dirent.h>
#include <signal.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <android-base/logging.h>
#include <android-base/strings.h>

#include "fuse_provider.h"
#include "fuse_sideload.h"
#include "install/install.h"
#include "recovery_ui/install_ux.h"
#include "recovery_utils/roots.h"

namespace fs = std::filesystem;

using android::volmgr::VolumeInfo;
using android::volmgr::VolumeManager;

// How long (in seconds) we wait for the fuse-provided package file to
// appear, before timing out.
static constexpr int SDCARD_INSTALL_TIMEOUT = 10;

// Returns the selected filename, "" when backed out, or "@" for home. Folders
// come first, packages newest first; Back goes up one folder and leaves at
// the top of 'path'.
std::string BrowseDirectory(const std::string& path, Device* device, RecoveryUI* ui, bool images,
                            const std::vector<install_ux::Shortcut>& shortcuts) {
  if (access(path.c_str(), R_OK | X_OK)) {
    PLOG(ERROR) << "error opening " << path;
    return "";
  }
  auto show = [&](const std::vector<std::string>& headers, const std::vector<std::string>& items,
                  size_t initial) -> size_t {
    size_t chosen = ui->ShowMenu(
        headers, items, initial, true,
        std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2));
    if (chosen == static_cast<size_t>(Device::kGoBack)) return install_ux::kBack;
    if (chosen == static_cast<size_t>(Device::kGoHome)) return install_ux::kHomeKey;
    return chosen;
  };
  auto choice = install_ux::Browse(path, shortcuts, images, show,
                                   images ? "Install: choose a zip or image" : "Install: choose a zip");
  if (choice.kind == install_ux::Choice::kHome) return "@";
  return choice.path;
}

std::string BrowseDirectory(const std::string& path, Device* device, RecoveryUI* ui, bool images) {
  return BrowseDirectory(path, device, ui, images, {});
}

static bool StartInstallPackageFuse(std::string_view path) {
  if (path.empty()) {
    return false;
  }

  constexpr auto FUSE_BLOCK_SIZE = 65536;
  bool is_block_map = android::base::ConsumePrefix(&path, "@");
  auto fuse_data_provider =
      is_block_map ? FuseBlockDataProvider::CreateFromBlockMap(std::string(path), FUSE_BLOCK_SIZE)
                   : FuseFileDataProvider::CreateFromFile(std::string(path), FUSE_BLOCK_SIZE);

  if (!fuse_data_provider || !fuse_data_provider->Valid()) {
    LOG(ERROR) << "Failed to create fuse data provider.";
    return false;
  }

  return run_fuse_sideload(std::move(fuse_data_provider)) == 0;
}

InstallResult InstallWithFuseFromPath(std::string_view path, Device* device) {
  // We used to use fuse in a thread as opposed to a process. Since accessing
  // through fuse involves going from kernel to userspace to kernel, it leads
  // to deadlock when a page fault occurs. (Bug: 26313124)
  auto ui = device->GetUI();
  pid_t child;
  if ((child = fork()) == 0) {
    bool status = StartInstallPackageFuse(path);

    _exit(status ? EXIT_SUCCESS : EXIT_FAILURE);
  }

  if (child < 0) {
    PLOG(ERROR) << "Cannot start FUSE package provider";
    return INSTALL_ERROR;
  }

  // A positive return from waitpid has already reaped the provider.
  // Never open a stale package or signal a PID we no longer own.
  InstallResult result = INSTALL_ERROR;
  int status;
  for (int i = 0; i < SDCARD_INSTALL_TIMEOUT; ++i) {
    const pid_t ready = TEMP_FAILURE_RETRY(waitpid(child, &status, WNOHANG));
    if (ready < 0) {
      PLOG(ERROR) << "Cannot wait for FUSE package provider";
      return INSTALL_ERROR;
    }
    if (ready == child) {
      LOG(ERROR) << "FUSE provider exited before the package was ready";
      return INSTALL_ERROR;
    }

    struct stat sb;
    if (TEMP_FAILURE_RETRY(stat(FUSE_SIDELOAD_HOST_PATHNAME, &sb)) == -1) {
      if (errno == ENOENT && i < SDCARD_INSTALL_TIMEOUT - 1) {
        sleep(1);
        continue;
      } else {
        LOG(ERROR) << "Timed out waiting for the fuse-provided package.";
        result = INSTALL_ERROR;
        kill(child, SIGKILL);
        break;
      }
    }
    auto package =
        Package::CreateFilePackage(FUSE_SIDELOAD_HOST_PATHNAME,
                                   std::bind(&RecoveryUI::SetProgress, ui, std::placeholders::_1));
    // The FUSE file provides the bytes. Keep the selected package's name
    // for the installer result and the install log.
    result = InstallPackage(package.get(), path, false, 0 /* retry_count */, device);
    break;
  }

  // Preserve the installation outcome even if provider cleanup fails.
  struct stat sb;
  TEMP_FAILURE_RETRY(stat(FUSE_SIDELOAD_HOST_EXIT_PATHNAME, &sb));
  if (TEMP_FAILURE_RETRY(waitpid(child, &status, 0)) < 0) {
    PLOG(ERROR) << "Cannot reap FUSE package provider";
  } else if (WIFSIGNALED(status)) {
    LOG(ERROR) << "FUSE provider killed by signal " << WTERMSIG(status);
  } else if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    LOG(ERROR) << "FUSE provider exited abnormally, status " << status;
  }

  return result;
}

InstallResult ApplyFromStorage(Device* device, VolumeInfo& vi) {
  auto ui = device->GetUI();
  if (!VolumeManager::Instance()->volumeMount(vi.mId)) {
    return INSTALL_NONE;
  }

  std::string path = BrowseDirectory(vi.mPath, device, ui);
  if (path.empty() || path == "@") {
    VolumeManager::Instance()->volumeUnmount(vi.mId);
    return INSTALL_NONE;
  }

  // Hint the install function to read from a block map file.
  if (android::base::EndsWithIgnoreCase(path, ".map")) {
    path = "@" + path;
  }

  ui->Print("\n-- Install %s ...\n", path.c_str());

  auto result = InstallWithFuseFromPath(path, device);

  VolumeManager::Instance()->volumeUnmount(vi.mId);
  return result;
}
