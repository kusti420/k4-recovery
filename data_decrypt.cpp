/*
 * mount_data(): the /data hook of the automount (recovery.cpp). Runs
 * /system/bin/datadecrypt, which unlocks metadata encryption and FBE user 0
 * with the Samsung Keymaster TA, and mounts /data. Never formats anything.
 * Progress goes to the startup step of the Activity panel and to the log.
 */

#include <stdio.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <thread>

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/strings.h>

#include "recovery_ui/data_lock.h"
#include "recovery_ui/ui.h"
#include "recovery_ui/ui_text.h"
#include "recovery_utils/roots.h"

static constexpr const char* kDecryptStatus = "/tmp/automount.status";

static bool DataMounted() {
  std::string m;
  android::base::ReadFileToString("/proc/self/mounts", &m);
  for (const auto& l : android::base::Split(m, "\n")) {
    auto f = android::base::Split(l, " ");
    if (f.size() > 1 && f[1] == "/data") return true;
  }
  return false;
}

// The /data step of this start has finished (mount_data ran to its end).
static std::atomic<bool> g_data_step_done{false};

// Runs datadecrypt with |args|, |input| on its stdin; every output line goes to
// the log and to |line|. Returns the exit code.
static int RunDecrypt(const char* arg, const std::string& input, const std::function<void(const std::string&)>& line) {
  int out[2], in[2];
  if (pipe(out) != 0) return -1;
  if (pipe(in) != 0) {
    close(out[0]);
    close(out[1]);
    return -1;
  }
  pid_t pid = fork();
  if (pid == 0) {
    dup2(in[0], STDIN_FILENO);
    dup2(out[1], STDOUT_FILENO);
    dup2(out[1], STDERR_FILENO);
    close(in[0]);
    close(in[1]);
    close(out[0]);
    close(out[1]);
    setenv("LD_LIBRARY_PATH", "/kmlib", 1);
    execl("/system/bin/datadecrypt", "datadecrypt", arg, nullptr);
    _exit(127);
  }
  close(in[0]);
  close(out[1]);
  if (!input.empty()) android::base::WriteFully(in[1], input.data(), input.size());
  close(in[1]);
  FILE* f = fdopen(out[0], "r");
  char buf[512];
  while (f && fgets(buf, sizeof(buf), f)) {
    std::string s = android::base::Trim(buf);
    LOG(INFO) << "datadecrypt: " << s;
    line(s);
  }
  if (f) fclose(f);
  int status = 0;
  waitpid(pid, &status, 0);
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static void CopyAdbKeys() {
  // adbd authorises with /adb_keys; the phone's own list lives on /data.
  // A ramdisk symlink to /data/misc/adb/adb_keys resolves by itself once /data is mounted;
  // writing through it fails with ELOOP (WriteStringToFile uses O_NOFOLLOW) and only logs an error.
  struct stat st;
  if (lstat("/adb_keys", &st) == 0) return;
  std::string keys;
  if (android::base::ReadFileToString("/data/misc/adb/adb_keys", &keys) &&
      android::base::WriteStringToFile(keys, "/adb_keys", 0644, 0, 0))
    LOG(INFO) << "Copied adb keys from /data";
}

static bool MountDataStep(std::string* why);

bool mount_data(std::string* why) {
  // The "run:Data: ..." steps end with this call: put back what the status said
  // before (the automount's own line, or nothing), so "Starting: mounts..." and
  // the last decrypt step do not stay on the Activity panel (ui_text.h).
  std::string before;
  android::base::ReadFileToString(kDecryptStatus, &before);
  const bool ok = MountDataStep(why);
  const std::string after = ui_text::AfterDataStep(before);
  if (after.empty()) unlink(kDecryptStatus);
  else android::base::WriteStringToFile(after, kDecryptStatus);
  g_data_step_done = true;
  return ok;
}

static bool MountDataStep(std::string* why) {
  if (DataMounted()) return true;
  android::base::WriteStringToFile("run:Decrypting Data...\n", kDecryptStatus);
  if (ensure_path_mounted("/metadata") != 0) {
    if (why) *why = "metadata partition not mounted";
    return false;
  }
  std::string last_error, locked;
  const int rc = RunDecrypt("--mount", "", [&](const std::string& s) {
    if (android::base::StartsWith(s, "step: "))
      android::base::WriteStringToFile("run:Data: " + s.substr(6) + "\n", kDecryptStatus);
    if (android::base::StartsWith(s, "error: ")) last_error = s.substr(7);
    if (android::base::StartsWith(s, "locked: ")) locked = s.substr(8);
  });
  LOG(INFO) << "datadecrypt exit " << rc;
  if (!DataMounted()) {
    if (why) *why = last_error.empty() ? "decryption failed (exit " + std::to_string(rc) + ")" : last_error;
    return false;
  }
  CopyAdbKeys();
  if (rc != 0) {
    android::base::WriteStringToFile(locked.empty() ? "error" : locked, kDataLockFile);
    if (why) *why = !locked.empty() ? "user 0 has a screen lock (" + locked + "): unlock it on the screen"
                                    : "user 0 storage still encrypted: " + last_error;
  } else {
    unlink(kDataLockFile);
  }
  return true;
}


// Asks for the screen lock while user 0's storage is locked; retries until it
// opens or the user skips. |wait_start|: first wait (up to 20 s) for the /data
// step of the start-up automount. Returns true when user 0 is unlocked.
bool data_unlock_prompt(RecoveryUI* ui, bool wait_start) {
  // The start-up automount runs in its own thread: wait while it is busy.
  for (int i = 0; wait_start && !g_data_step_done && i < 200; ++i) {
    std::string st;
    android::base::ReadFileToString(kDecryptStatus, &st);
    if (!android::base::StartsWith(st, "run:")) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  std::string kind;
  if (!android::base::ReadFileToString(kDataLockFile, &kind)) return DataMounted();
  kind = android::base::Trim(kind);
  const int k = kind == "pin" ? 0 : kind == "password" ? 1 : kind == "pattern" ? 2 : -1;
  if (k < 0) return false;
  const char* noun = k == 0 ? "PIN" : k == 1 ? "password" : "pattern";
  std::string error;
  int attempts = 0;
  for (;;) {
    std::string cred;
    if (!ui->AskCredential(k, "Unlock data",
                           std::string("Enter the screen lock ") + noun, error, attempts,
                           &cred)) {
      LOG(INFO) << "Data unlock skipped: user 0 storage stays locked";
      return false;
    }
    ++attempts;
    std::string last_error, retry;
    const int rc = RunDecrypt("--unlock", cred + "\n", [&](const std::string& s) {
      if (android::base::StartsWith(s, "error: ")) last_error = s.substr(7);
      if (android::base::StartsWith(s, "retry: ")) retry = s.substr(7);
    });
    std::fill(cred.begin(), cred.end(), '\0');
    if (rc == 0) {
      ui->EndCredential();
      unlink(kDataLockFile);
      CopyAdbKeys();
      LOG(INFO) << "Data unlocked after " << attempts << " attempt(s)";
      return true;
    }
    if (rc == 4) {
      error = std::string("Wrong ") + noun;
    } else if (rc == 5) {
      const long ms = strtol(retry.c_str(), nullptr, 10);
      error = "Too many attempts: wait " + std::to_string((ms + 999) / 1000) + " s, then try again";
    } else {
      error = last_error.empty() ? "Unlock failed (code " + std::to_string(rc) + ")" : last_error;
    }
  }
}
