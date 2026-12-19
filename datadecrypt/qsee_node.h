// /dev/qseecom ownership for qseecomd in recovery.
//
// qseecomd starts its first listeners (RPMB, SSD) as root, then drops to
// uid/gid system (1000) and opens /dev/qseecom again for the rest: the file
// system listener (libdrmfs) among them. That listener serves the Keymaster
// TA's tz_load/tz_save of the gatekeeper failure records, which live in
// /data/vendor/gatekeeper/gatekeeper.<uid> (the same files Android uses).
// Recovery's ueventd leaves /dev/qseecom root:root 0660, so after the drop the
// open fails with EACCES, the listener never registers, the TA cannot read its
// record and rejects every credential (-506, counter forced to 10).
// Stock vendor ueventd.rc: "/dev/qseecom 0660 system drmrpc".
#pragma once

#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace qsee_node {

constexpr uid_t kOwner = 1000;  // AID_SYSTEM
constexpr gid_t kGroup = 1026;  // AID_DRMRPC
constexpr mode_t kMode = 0660;

// Gives |path| the stock owner, group and mode. True when it has them after.
inline bool Prepare(const char* path, uid_t owner = kOwner, gid_t group = kGroup) {
  chown(path, owner, group);
  chmod(path, kMode);
  struct stat st;
  return stat(path, &st) == 0 && st.st_uid == owner && st.st_gid == group &&
         (st.st_mode & 07777) == kMode;
}

}  // namespace qsee_node
