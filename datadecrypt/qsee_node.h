// /dev/qseecom ownership for qseecomd in recovery.
//
// qseecomd starts its first listeners (RPMB, SSD) as root, then drops to
// uid/gid system (1000) and opens /dev/qseecom again for the rest: the file
// system listener (libdrmfs) among them. That listener serves the Keymaster
// TA's tz_load/tz_save of the gatekeeper failure records, which live in
// /data/vendor/gatekeeper/gatekeeper.<uid> (the same files Android uses).
// Recovery's ueventd leaves /dev/qseecom and /dev/ion root:root, so after the
// drop the opens fail with EACCES, the listener never registers, the TA cannot
// read its record and rejects every credential (-506, counter forced to 10).
// The table below copies the stock vendor ueventd.rc lines for these nodes.
#pragma once

#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace qsee_node {

constexpr uid_t kSystem = 1000;  // AID_SYSTEM
constexpr gid_t kDrmrpc = 1026;  // AID_DRMRPC

struct Node {
  const char* path;
  mode_t mode;
  uid_t owner;
  gid_t group;
  const char* owner_name;  // as written in ueventd.rc
  const char* group_name;
};

// Stock vendor ueventd.rc lines qseecomd (uid system) needs.
constexpr Node kNodes[] = {
    {"/dev/qseecom", 0660, kSystem, kDrmrpc, "system", "drmrpc"},
    {"/dev/ion", 0664, kSystem, kSystem, "system", "system"},
    {"/dev/qce", 0660, kSystem, kDrmrpc, "system", "drmrpc"},
    {"/dev/smcinvoke", 0660, kSystem, kDrmrpc, "system", "drmrpc"},
};

// Gives |path| the owner, group and mode. True when it has them after.
inline bool Prepare(const char* path, mode_t mode, uid_t owner, gid_t group) {
  chown(path, owner, group);
  chmod(path, mode);
  struct stat st;
  return stat(path, &st) == 0 && st.st_uid == owner && st.st_gid == group &&
         (st.st_mode & 07777) == mode;
}

}  // namespace qsee_node
