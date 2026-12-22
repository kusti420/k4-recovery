/*
 * Copyright (C) 2012 The Android Open Source Project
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

#include "install/adb_install.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <functional>
#include <map>
#include <mutex>
#include <utility>
#include <vector>

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/memory.h>
#include <android-base/properties.h>
#include <android-base/strings.h>
#include <android-base/unique_fd.h>

#include "fuse_sideload.h"
#include "recovery_ui/install_ux.h"
#include "install/install.h"
#include "install/wipe_data.h"
#include "minadbd/types.h"
#include "otautil/sysutil.h"
#include "recovery_ui/device.h"
#include "recovery_ui/sideload_status.h"
#include "recovery_ui/ui.h"

// A CommandFunction returns a pair of (result, should_continue), which indicates the command
// execution result and whether it should proceed to the next iteration. The execution result will
// always be sent to the minadbd side.
using CommandFunction = std::function<std::pair<bool, bool>()>;

static bool SetUsbConfig(const std::string& state) {
  android::base::SetProperty("sys.usb.config", state);
  return android::base::WaitForProperty("sys.usb.state", state);
}

// Parses the minadbd command in |message|; returns MinadbdCommand::kError upon errors.
static MinadbdCommand ParseMinadbdCommand(const std::string& message) {
  if (!android::base::StartsWith(message, kMinadbdCommandPrefix)) {
    LOG(ERROR) << "Failed to parse command in message " << message;
    return MinadbdCommand::kError;
  }

  auto cmd_code_string = message.substr(strlen(kMinadbdCommandPrefix));
  auto cmd_code = android::base::get_unaligned<uint32_t>(cmd_code_string.c_str());
  if (cmd_code >= static_cast<uint32_t>(MinadbdCommand::kError)) {
    LOG(ERROR) << "Unsupported command code: " << cmd_code;
    return MinadbdCommand::kError;
  }

  return static_cast<MinadbdCommand>(cmd_code);
}

static bool WriteStatusToFd(MinadbdCommandStatus status, int fd) {
  char message[kMinadbdMessageSize];
  memcpy(message, kMinadbdStatusPrefix, strlen(kMinadbdStatusPrefix));
  android::base::put_unaligned(message + strlen(kMinadbdStatusPrefix), status);

  if (!android::base::WriteFully(fd, message, kMinadbdMessageSize)) {
    PLOG(ERROR) << "Failed to write message " << message;
    return false;
  }
  return true;
}

// What happened in the current sideload round, for the page that follows it.
// The listener thread writes these while the page thread reads them.
static struct Round {
  std::atomic<bool> started{ false };       // the PC sent an install command
  std::atomic<bool> fuse_timeout{ false };  // ... but never started serving the package
  std::atomic<bool> usb_after{ true };      // cable state when the install ended
  std::atomic<bool> installed{ false };     // the package reached InstallPackage
  std::mutex menu_mutex;  // waiting menu yields input before the installer can prompt
  bool cancelled = false;                   // the person pressed Cancel
  void Reset() {
    started = false;
    fuse_timeout = false;
    usb_after = true;
    installed = false;
    cancelled = false;
  }
} sideload_round;

// Installs the package from FUSE. Returns the installation result and whether it should continue
// waiting for new commands.
static auto AdbInstallPackageHandler(Device* device, InstallResult* result) {
  // How long (in seconds) we wait for the package path to be ready. It doesn't need to be too long
  // because the minadbd service has already issued an install command. FUSE_SIDELOAD_HOST_PATHNAME
  // will start to exist once the host connects and starts serving a package. Poll for its
  // appearance. (Note that inotify doesn't work with FUSE.)
  auto ui = device->GetUI();
  constexpr int ADB_INSTALL_TIMEOUT = 15;
  bool should_continue = true;
  sideload_round.started = true;
  *result = INSTALL_ERROR;
  for (int i = 0; i < ADB_INSTALL_TIMEOUT; ++i) {
    struct stat st;
    if (stat(FUSE_SIDELOAD_HOST_PATHNAME, &st) != 0) {
      if (errno == ENOENT && i < ADB_INSTALL_TIMEOUT - 1) {
        sleep(1);
        continue;
      } else {
        should_continue = false;
        // The retry decision runs after ShowMenu returns. Wake it even
        // when FUSE never provided a package and USB stayed connected.
        sideload_round.fuse_timeout = true;
        ui->CancelWaitKey();
        sideload_round.usb_after = install_ux::UsbState() != 0;
        LOG(ERROR) << "Timed out waiting for fuse to be ready.";
        ui->Print("\nThe PC did not start sending the package.\n\n");
        break;
      }
    }
    ui->CancelWaitKey();
    {
      std::lock_guard<std::mutex> handoff(sideload_round.menu_mutex);
      if (sideload_round.cancelled) {
        should_continue = false;
        break;
      }
    }

    auto package =
        Package::CreateFilePackage(FUSE_SIDELOAD_HOST_PATHNAME,
                                   std::bind(&RecoveryUI::SetProgress, ui, std::placeholders::_1));
    *result = InstallPackage(package.get(), FUSE_SIDELOAD_HOST_PATHNAME, false, 0, device);
    sideload_round.installed = true;
    // Sampled now, before the USB config is torn down (that reads as unplugged).
    sideload_round.usb_after = install_ux::UsbState() != 0;
    break;
  }

  // Calling stat() on this magic filename signals the FUSE to exit.
  struct stat st;
  stat(FUSE_SIDELOAD_HOST_EXIT_PATHNAME, &st);
  // The transfer is over once the install has run: its result belongs to the
  // install operation (operation.h), so the transfer status leaves the panel
  // here. Left in place, the last "Receiving 100%" replaced Done/Failed.
  if (sideload_round.installed) sideload_status::Clear();
  return std::make_pair(*result == INSTALL_SUCCESS, should_continue);
}

static auto AdbRebootHandler(MinadbdCommand command, InstallResult* result,
                             Device::BuiltinAction* reboot_action) {
  // Use Device::REBOOT_{FASTBOOT,RECOVERY,RESCUE}, instead of the ones with ENTER_. This allows
  // rebooting back into fastboot/recovery/rescue mode through bootloader, which may use a newly
  // installed bootloader/recovery image.
  switch (command) {
    case MinadbdCommand::kRebootBootloader:
      *reboot_action = Device::REBOOT_BOOTLOADER;
      break;
    case MinadbdCommand::kRebootFastboot:
      *reboot_action = Device::REBOOT_FASTBOOT;
      break;
    case MinadbdCommand::kRebootRecovery:
      *reboot_action = Device::REBOOT_RECOVERY;
      break;
    case MinadbdCommand::kRebootRescue:
      *reboot_action = Device::REBOOT_RESCUE;
      break;
    case MinadbdCommand::kRebootAndroid:
    default:
      *reboot_action = Device::REBOOT;
      break;
  }
  *result = INSTALL_REBOOT;
  return std::make_pair(true, false);
}

// Parses and executes the command from minadbd. Returns whether the caller should keep waiting for
// next command.
static bool HandleMessageFromMinadbd(int socket_fd,
                                     const std::map<MinadbdCommand, CommandFunction>& command_map) {
  char buffer[kMinadbdMessageSize];
  if (!android::base::ReadFully(socket_fd, buffer, kMinadbdMessageSize)) {
    PLOG(ERROR) << "Failed to read message from minadbd";
    return false;
  }

  std::string message(buffer, buffer + kMinadbdMessageSize);
  auto command_type = ParseMinadbdCommand(message);
  if (command_type == MinadbdCommand::kError) {
    return false;
  }
  if (!command_map.contains(command_type)) {
    LOG(ERROR) << "Unsupported command: "
               << android::base::get_unaligned<unsigned int>(
                      message.substr(strlen(kMinadbdCommandPrefix)).c_str());
    return false;
  }

  // We have received a valid command, execute the corresponding function.
  const auto& command_func = command_map.at(command_type);
  const auto [result, should_continue] = command_func();
  LOG(INFO) << "Command " << static_cast<uint32_t>(command_type) << " finished with " << result;
  if (!WriteStatusToFd(result ? MinadbdCommandStatus::kSuccess : MinadbdCommandStatus::kFailure,
                       socket_fd)) {
    return false;
  }
  return should_continue;
}

// TODO(xunchang) add a wrapper function and kill the minadbd service there.
static void ListenAndExecuteMinadbdCommands(
    RecoveryUI* ui, pid_t minadbd_pid, android::base::unique_fd&& socket_fd,
    const std::map<MinadbdCommand, CommandFunction>& command_map) {
  android::base::unique_fd epoll_fd(epoll_create1(O_CLOEXEC));
  if (epoll_fd == -1) {
    PLOG(ERROR) << "Failed to create epoll";
    kill(minadbd_pid, SIGKILL);
    return;
  }

  constexpr int EPOLL_MAX_EVENTS = 10;
  struct epoll_event ev = {};
  ev.events = EPOLLIN | EPOLLHUP;
  ev.data.fd = socket_fd.get();
  struct epoll_event events[EPOLL_MAX_EVENTS];
  if (epoll_ctl(epoll_fd.get(), EPOLL_CTL_ADD, socket_fd.get(), &ev) == -1) {
    PLOG(ERROR) << "Failed to add socket fd to epoll";
    kill(minadbd_pid, SIGKILL);
    return;
  }

  // Set the timeout to be 300s when waiting for minadbd commands.
  constexpr int TIMEOUT_MILLIS = 300 * 1000;
  while (true) {
    // Reset the progress bar and the background image before each command.
    ui->SetProgressType(RecoveryUI::EMPTY);
    ui->SetBackground(RecoveryUI::NO_COMMAND);

    // Poll for the status change of the socket_fd, and handle the message if the fd is ready to
    // read.
    int event_count =
        TEMP_FAILURE_RETRY(epoll_wait(epoll_fd.get(), events, EPOLL_MAX_EVENTS, TIMEOUT_MILLIS));
    if (event_count == -1) {
      PLOG(ERROR) << "Failed to wait for epoll events";
      kill(minadbd_pid, SIGKILL);
      return;
    }
    if (event_count == 0) {
      LOG(ERROR) << "Timeout waiting for messages from minadbd";
      kill(minadbd_pid, SIGKILL);
      return;
    }

    for (int n = 0; n < event_count; n++) {
      if (events[n].events & EPOLLHUP) {
        LOG(INFO) << "Socket has been closed";
        kill(minadbd_pid, SIGKILL);
        return;
      }
      if (!HandleMessageFromMinadbd(socket_fd.get(), command_map)) {
        kill(minadbd_pid, SIGKILL);
        return;
      }
    }
  }
}

// Recovery starts minadbd service as a child process, and spawns another thread to listen for the
// message from minadbd through a socket pair. Here is an example to execute one command from adb
// host.
//  a. recovery                    b. listener thread               c. minadbd service
//
//  a1. create socket pair
//  a2. fork minadbd service
//                                                                c3. wait for the adb commands
//                                                                    from host
//                                                                c4. after receiving host commands:
//                                                                  1) set up pre-condition (i.e.
//                                                                     start fuse for adb sideload)
//                                                                  2) issue command through
//                                                                     socket.
//                                                                  3) wait for result
//  a5. start listener thread
//                               b6. listen for message from
//                                   minadbd in a loop.
//                               b7. After receiving a minadbd
//                                   command from socket
//                                 1) execute the command function
//                                 2) send the result back to
//                                    minadbd
//  ......
//                                                                 c8. exit upon receiving the
//                                                                     result
// a9.  wait for listener thread
//      to exit.
//
// a10. wait for minadbd to
//      exit
//                               b11. exit the listening loop
//
static void CreateMinadbdServiceAndExecuteCommands(
    Device* device, const std::map<MinadbdCommand, CommandFunction>& command_map,
    bool rescue_mode, install_ux::Link link) {
  signal(SIGPIPE, SIG_IGN);

  android::base::unique_fd recovery_socket;
  android::base::unique_fd minadbd_socket;
  if (!android::base::Socketpair(AF_UNIX, SOCK_STREAM, 0, &recovery_socket, &minadbd_socket)) {
    PLOG(ERROR) << "Failed to create socket";
    return;
  }

  pid_t child = fork();
  if (child == -1) {
    PLOG(ERROR) << "Failed to fork child process";
    return;
  }
  if (child == 0) {
    recovery_socket.reset();
    std::vector<std::string> minadbd_commands = {
      "/system/bin/minadbd",
      "--socket_fd",
      std::to_string(minadbd_socket.release()),
    };
    if (rescue_mode) {
      minadbd_commands.push_back("--rescue");
    }
    auto exec_args = StringVectorToNullTerminatedArray(minadbd_commands);
    execv(exec_args[0], exec_args.data());
    _exit(EXIT_FAILURE);
  }

  minadbd_socket.reset();

  // We need to call SetUsbConfig() after forking minadbd service. Because the function waits for
  // the usb state to be updated, which depends on sys.usb.ffs.ready=1 set in the adb daemon.
  if (!SetUsbConfig("sideload")) {
    LOG(ERROR) << "Failed to set usb config to sideload";
    return;
  }

  RecoveryUI* ui = device->GetUI();
  std::unique_lock<std::mutex> reader(sideload_round.menu_mutex);
  std::thread listener_thread([&]() {
    ListenAndExecuteMinadbdCommands(ui, child, std::move(recovery_socket), command_map);
    // Also leave the waiting page on HUP, listener setup failure and timeout.
    ui->CancelWaitKey();
  });

  if (ui->IsTextVisible()) {
    // The page follows the cable: a watcher asks for a redraw when the USB
    // state changes. A message from the last round (cable pulled) stays until
    // the state changes.
    std::atomic<bool> stop{ false };
    std::atomic<int> usb{ install_ux::UsbState() };
    std::thread watcher([&]() {
      while (!stop) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        int now = install_ux::UsbState();
        if (now != usb.exchange(now)) ui->onVolumeChanged();
      }
    });
    int shown_usb = usb;
    size_t chosen_item;
    for (;;) {
      if (usb != shown_usb) {
        shown_usb = usb;
        link = install_ux::LinkFor(shown_usb);
      } else if (link != install_ux::Link::kLost && link != install_ux::Link::kNotSent) {
        link = install_ux::LinkFor(shown_usb);
      }
      std::vector<std::string> headers =
          rescue_mode ? std::vector<std::string>{ "Rescue mode" } : install_ux::SideloadHeaders(link);
      chosen_item = ui->ShowMenu(
          headers, { "Cancel" }, 0, true,
          std::bind(&Device::HandleMenuKey, device, std::placeholders::_1, std::placeholders::_2),
          true /* refreshable */);
      if (chosen_item != static_cast<size_t>(Device::kRefresh)) break;
    }
    stop = true;
    watcher.join();

    if (chosen_item != Device::kDoSideload) {
      // Kill minadbd if 'cancel' was selected, to abort sideload.
      sideload_round.cancelled = true;
      kill(child, SIGKILL);
    }
  }

  reader.unlock();
  if (listener_thread.joinable()) {
    listener_thread.join();
  }
  ui->ClearSideloadWake();

  int status;
  waitpid(child, &status, 0);
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    if (WEXITSTATUS(status) == MinadbdErrorCode::kMinadbdAdbVersionError) {
      LOG(ERROR) << "\nYou need adb 1.0.32 or newer to sideload\nto this device.\n";
      device->GetUI()->Print("\nThe adb on the PC is too old. Update it to 1.0.32 or newer.\n");
    } else if (!WIFSIGNALED(status)) {
      LOG(ERROR) << "\n(adbd status " << WEXITSTATUS(status) << ")";
    }
  }

  signal(SIGPIPE, SIG_DFL);
}

InstallResult ApplyFromAdb(Device* device, bool rescue_mode, Device::BuiltinAction* reboot_action) {
  // Save the usb state to restore after the sideload operation.
  std::string usb_state = android::base::GetProperty("sys.usb.state", "none");
  // Clean up state and stop adbd.
  if (usb_state != "none" && !SetUsbConfig("none")) {
    LOG(ERROR) << "Failed to clear USB config";
    return INSTALL_ERROR;
  }

  RecoveryUI* ui = device->GetUI();

  InstallResult install_result = INSTALL_NONE;
  std::map<MinadbdCommand, CommandFunction> command_map{
    { MinadbdCommand::kInstall, std::bind(&AdbInstallPackageHandler, device, &install_result) },
    { MinadbdCommand::kRebootAndroid, std::bind(&AdbRebootHandler, MinadbdCommand::kRebootAndroid,
                                                &install_result, reboot_action) },
    { MinadbdCommand::kRebootBootloader,
      std::bind(&AdbRebootHandler, MinadbdCommand::kRebootBootloader, &install_result,
                reboot_action) },
    { MinadbdCommand::kRebootFastboot, std::bind(&AdbRebootHandler, MinadbdCommand::kRebootFastboot,
                                                 &install_result, reboot_action) },
    { MinadbdCommand::kRebootRecovery, std::bind(&AdbRebootHandler, MinadbdCommand::kRebootRecovery,
                                                 &install_result, reboot_action) },
    { MinadbdCommand::kRebootRescue,
      std::bind(&AdbRebootHandler, MinadbdCommand::kRebootRescue, &install_result, reboot_action) },
  };

  if (!rescue_mode) {
    sideload_status::Status waiting;
    waiting.state = "Waiting";
    sideload_status::Write(waiting);
    ui->SideloadWaiting(true);
    // The sideload page and the Activity panel say this while it is true; a
    // console line stayed after the sideload ended (ui_text.h).
    LOG(INFO) << "Waiting for adb sideload from the PC";
  } else {
    command_map.emplace(MinadbdCommand::kWipeData, [&device]() {
      device->manual_install.Start();
      bool result = WipeData(device);
      return std::make_pair(result, true);
    });
    command_map.emplace(MinadbdCommand::kNoOp, []() { return std::make_pair(true, true); });

    ui->Print("\n\nWaiting for rescue commands...\n");
  }

  // A pulled cable, or a PC that never started sending, returns to the
  // waiting page instead of leaving sideload. Cancel, a finished install or a
  // failed package end it.
  install_ux::Link link = install_ux::Link::kUnknown;
  for (;;) {
    sideload_round.Reset();
    install_result = INSTALL_NONE;
    CreateMinadbdServiceAndExecuteCommands(device, command_map, rescue_mode, link);

    const bool installed = install_result == INSTALL_SUCCESS || install_result == INSTALL_REBOOT;
    const bool wait_again = !rescue_mode && ui->IsTextVisible() && !ui->IsSideloadAutoReboot() &&
        install_ux::AfterSideload(installed, sideload_round.started, sideload_round.fuse_timeout,
                                 sideload_round.usb_after, sideload_round.cancelled,
                                 &link) == install_ux::Next::kWaitAgain;
    // Keep Waiting through timeout retries. Only a terminal exit retires it.
    if (!wait_again) {
      std::string line;
      android::base::ReadFileToString(sideload_status::Path(), &line);
      const auto s = sideload_status::Parse(line, time(nullptr));
      if (s.state == "Waiting") {
        sideload_status::Clear();
        ui->SideloadWaiting(false);
      } else if (s.state == "Receiving" && !sideload_round.installed) {
        sideload_status::Status failed = s;
        failed.state = "Failed";
        failed.message = "transfer stopped before the install ran";
        sideload_status::Write(failed);
      }
    }

    // Clean up before switching to the older state, for example setting the state
    // to none sets sys/class/android_usb/android0/enable to 0.
    if (!SetUsbConfig("none")) {
      LOG(ERROR) << "Failed to clear USB config";
    }
    if (!wait_again) break;
    LOG(INFO) << install_ux::SideloadHeaders(link).back();  // the page shows it (ui_text.h)
    ui->SetBackground(RecoveryUI::NO_COMMAND);
    sideload_status::Status again;
    again.state = "Waiting";
    sideload_status::Write(again);
    ui->SideloadWaiting(true);
  }

  if (usb_state != "none") {
    if (!SetUsbConfig(usb_state)) {
      LOG(ERROR) << "Failed to set USB config to " << usb_state;
    }
  }

  return install_result;
}
