/*
 * mount_data(): the /data hook of the automount (recovery.cpp). Runs
 * /system/bin/datadecrypt, which unlocks metadata encryption and FBE user 0
 * with the Samsung Keymaster TA, and mounts /data. Never formats anything.
 * Progress goes to the startup step of the Activity panel and to the log.
 */

#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

#include <string>

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/strings.h>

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

bool mount_data(std::string* why) {
  if (DataMounted()) return true;
  android::base::WriteStringToFile("run:Decrypting Data...\n", kDecryptStatus);
  if (ensure_path_mounted("/metadata") != 0) {
    if (why) *why = "metadata partition not mounted";
    return false;
  }
  int fds[2];
  if (pipe(fds) != 0) return false;
  pid_t pid = fork();
  if (pid == 0) {
    dup2(fds[1], STDOUT_FILENO);
    dup2(fds[1], STDERR_FILENO);
    close(fds[0]);
    close(fds[1]);
    setenv("LD_LIBRARY_PATH", "/kmlib", 1);
    execl("/system/bin/datadecrypt", "datadecrypt", nullptr);
    _exit(127);
  }
  close(fds[1]);
  FILE* in = fdopen(fds[0], "r");
  std::string last_error, locked;
  char line[512];
  while (in && fgets(line, sizeof(line), in)) {
    std::string s = android::base::Trim(line);
    LOG(INFO) << "datadecrypt: " << s;
    if (android::base::StartsWith(s, "step: "))
      android::base::WriteStringToFile("run:Data: " + s.substr(6) + "\n", kDecryptStatus);
    if (android::base::StartsWith(s, "error: ")) last_error = s.substr(7);
    if (android::base::StartsWith(s, "locked: ")) locked = s.substr(8);
  }
  if (in) fclose(in);
  int status = 0;
  waitpid(pid, &status, 0);
  int rc = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
  LOG(INFO) << "datadecrypt exit " << rc;
  if (!DataMounted()) {
    if (why) *why = last_error.empty() ? "decryption failed (exit " + std::to_string(rc) + ")" : last_error;
    return false;
  }
  // adbd authorises with /adb_keys; the phone's own list lives on /data.
  if (access("/adb_keys", F_OK) != 0) {
    std::string keys;
    if (android::base::ReadFileToString("/data/misc/adb/adb_keys", &keys) &&
        android::base::WriteStringToFile(keys, "/adb_keys", 0644, 0, 0))
      LOG(INFO) << "Copied adb keys from /data";
  }
  if (rc != 0 && why) *why = !locked.empty() ? locked : "user 0 storage still encrypted: " + last_error;
  return true;
}
