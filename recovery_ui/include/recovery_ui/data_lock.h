#pragma once
// /data mounted but user 0's storage still encrypted (screen lock not given,
// or its key failed): mount_data() (data_decrypt.cpp) keeps this file while it
// lasts, with the lock kind (pin, password, pattern) or "error". Pages that
// read /data show kDataLockedText instead of an empty or scrambled list.
#include <unistd.h>

constexpr const char* kDataLockFile = "/tmp/data.locked";
constexpr const char* kDataLockedText = "Data is locked: unlock it in Mount > Data";

inline bool DataLocked() {
  return access(kDataLockFile, F_OK) == 0;
}
