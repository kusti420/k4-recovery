#pragma once
// Install queue: add several zips, reorder them, flash in order, stop at the
// first failure. Every zip still goes through InstallPackage and its checks.
#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include "recovery_ui/install_ux.h"

namespace install_queue {
struct Queue {
  std::vector<std::string> paths;
  bool Add(const std::string& path) {
    if (path.empty() || std::find(paths.begin(), paths.end(), path) != paths.end()) return false;
    paths.push_back(path);
    return true;
  }
  bool MoveUp(size_t i) {
    if (i == 0 || i >= paths.size()) return false;
    std::swap(paths[i - 1], paths[i]);
    return true;
  }
  bool MoveDown(size_t i) { return i + 1 < paths.size() && MoveUp(i + 1); }
  bool Remove(size_t i) {
    if (i >= paths.size()) return false;
    paths.erase(paths.begin() + i);
    return true;
  }
  // Runs install(path) in order; returns how many succeeded. Stops at the
  // first one that does not return true.
  size_t Run(const std::function<bool(const std::string&)>& install) const {
    size_t done = 0;
    for (auto& p : paths) {
      // Match the single-package picker. Keep the real path for queue labels
      // and duplicate detection, and mark a block map only for FUSE.
      if (install_ux::EndsWithNoCase(p, ".map")) {
        if (!install("@" + p)) break;
      } else if (!install(p)) {
        break;
      }
      done++;
    }
    return done;
  }
};
inline std::string BaseName(const std::string& p) {
  auto slash = p.rfind('/');
  return slash == std::string::npos ? p : p.substr(slash + 1);
}
}  // namespace install_queue

#ifndef CUSTOM_QUEUE_HOST_TEST
#include <android-base/properties.h>

#include "install/fuse_install.h"
#include "recovery_ui/device.h"
#include "recovery_ui/volume_use.h"

namespace install_queue {
using android::volmgr::VolumeManager;
inline InstallResult QueuePage(Device* device) {
  auto ui = device->GetUI();
  auto choose = [&](const std::vector<std::string>& h, const std::vector<std::string>& items,
                    size_t initial = 0) {
    return ui->ShowMenu(h, items, initial, true,
                        std::bind(&Device::HandleMenuKey, device, std::placeholders::_1,
                                  std::placeholders::_2));
  };
  const bool ab = android::base::GetBoolProperty("ro.build.ab_update", false);
  Queue q;
  std::vector<std::string> mounted;
  auto unmount = [&]() {
    for (auto& id : mounted) VolumeManager::Instance()->volumeUnmount(id);
  };
  std::string status;
  for (;;) {
    std::vector<std::string> items{"Back", "Add zip",
                                   "Flash " + std::to_string(q.paths.size()) + " zips in order"};
    for (size_t i = 0; i < q.paths.size(); i++)
      items.push_back(std::to_string(i + 1) + ". " + BaseName(q.paths[i]));
    size_t c = choose({"Install queue", status.empty() ? "Stops at the first failure" : status},
                      items);
    status.clear();
    if (c == 0 || c >= items.size()) {
      unmount();
      return INSTALL_NONE;
    }
    if (c == 1) {
      if (ab && !q.paths.empty()) {
        status = "A/B: one zip per boot";
        continue;
      }
      std::vector<VolumeInfo> volumes;
      VolumeManager::Instance()->getVolumeInfo(volumes);
      volumes.erase(std::remove_if(volumes.begin(), volumes.end(),
                                   [](const VolumeInfo& v) { return !v.mMountable; }),
                    volumes.end());
      std::vector<std::string> labels;
      for (auto& v : volumes) labels.push_back(v.mLabel);
      if (volumes.empty()) {
        status = "No storage found";
        continue;
      }
      size_t v = choose({"Add zip from"}, labels);
      if (v >= volumes.size()) continue;
      if (std::find(mounted.begin(), mounted.end(), volumes[v].mId) == mounted.end()) {
        bool owned = false;  // automount may hold it already: then leave it mounted
        if (!volume_use::Acquire(volume_use::MountedAt(volumes[v].mPath),
                                 [&] { return VolumeManager::Instance()->volumeMount(volumes[v].mId); }, &owned)) {
          status = "Mount failed";
          continue;
        }
        if (owned) mounted.push_back(volumes[v].mId);
      }
      auto path = BrowseDirectory(volumes[v].mPath, device, ui);
      if (path.empty() || path == "@") continue;
      if (!q.Add(path)) status = "Already in the queue";
      continue;
    }
    if (c == 2) {
      if (q.paths.empty()) continue;
      if (choose({"Flash in this order?"}, {"Cancel", "Flash"}) != 1) continue;
      InstallResult last = INSTALL_NONE;
      size_t done = q.Run([&](const std::string& path) {
        ui->Print("\n-- Install %s ...\n", path.c_str());
        last = InstallWithFuseFromPath(path, device);
        return last == INSTALL_SUCCESS;
      });
      unmount();
      if (done < q.paths.size())
        ui->Print("Queue stopped at %s: %zu of %zu flashed\n", BaseName(q.paths[done]).c_str(),
                  done, q.paths.size());
      else
        ui->Print("Queue complete: %zu zips flashed\n", done);
      return last;
    }
    size_t i = c - 3;
    size_t a = choose({BaseName(q.paths[i])}, {"Back", "Move up", "Move down", "Remove"});
    if (a == 1) q.MoveUp(i);
    if (a == 2) q.MoveDown(i);
    if (a == 3) q.Remove(i);
  }
}
}  // namespace install_queue
#endif
