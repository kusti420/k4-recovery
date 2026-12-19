// Host test of datadecrypt/qsee_node.h: Prepare sets owner, group and mode and
// reports a node it could not set; with a vendor ueventd.rc as argument, every
// table row must match the stock line for that node.
#include "../../datadecrypt/qsee_node.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <fstream>
#include <sstream>
#include <string>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

int main(int argc, char** argv) {
  char path[] = "/tmp/qsee_node.XXXXXX";
  int fd = mkstemp(path);
  CHECK(fd >= 0);
  close(fd);
  chmod(path, 0600);
  CHECK(qsee_node::Prepare(path, 0664, getuid(), getgid()));
  struct stat st;
  CHECK(stat(path, &st) == 0 && (st.st_mode & 07777) == 0664);
  if (getuid() != 0) CHECK(!qsee_node::Prepare(path, 0660, qsee_node::kSystem, qsee_node::kDrmrpc));
  unlink(path);
  CHECK(!qsee_node::Prepare(path, 0660, getuid(), getgid()));
  bool has_qseecom = false, has_ion = false;
  for (const auto& n : qsee_node::kNodes) {
    has_qseecom |= !strcmp(n.path, "/dev/qseecom");
    has_ion |= !strcmp(n.path, "/dev/ion");
  }
  CHECK(has_qseecom && has_ion);
  if (argc > 1) {
    std::ifstream f(argv[1]);
    CHECK(f.good());
    std::string line;
    int matched = 0;
    while (std::getline(f, line)) {
      std::istringstream in(line);
      std::string p, mode, owner, group;
      if (!(in >> p >> mode >> owner >> group)) continue;
      for (const auto& n : qsee_node::kNodes) {
        if (p != n.path) continue;
        ++matched;
        bool same = strtol(mode.c_str(), nullptr, 8) == n.mode && owner == n.owner_name &&
                    group == n.group_name;
        if (!same) fprintf(stderr, "FAIL %s: stock is %s\n", n.path, line.c_str());
        CHECK(same);
      }
    }
    CHECK(matched == int(sizeof(qsee_node::kNodes) / sizeof(qsee_node::kNodes[0])));
  }
  if (fails) return 1;
  puts("qsee_node: ok");
  return 0;
}
