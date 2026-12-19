// Host test of datadecrypt/qsee_node.h: the node gets owner, group and mode,
// and the stock values match the vendor ueventd.rc line.
#include "../../datadecrypt/qsee_node.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

int main(int argc, char** argv) {
  CHECK(qsee_node::kOwner == 1000 && qsee_node::kGroup == 1026 && qsee_node::kMode == 0660);
  char path[] = "/tmp/qsee_node.XXXXXX";
  if (argc > 1) snprintf(path, sizeof(path), "%s", argv[1]);
  int fd = mkstemp(path);
  CHECK(fd >= 0);
  close(fd);
  chmod(path, 0600);
  // As an ordinary user only our own ids are allowed; the mode must still be fixed.
  CHECK(qsee_node::Prepare(path, getuid(), getgid()));
  struct stat st;
  CHECK(stat(path, &st) == 0 && (st.st_mode & 07777) == 0660);
  // A node with the wrong owner is reported, not silently accepted.
  if (getuid() != 0) CHECK(!qsee_node::Prepare(path));
  unlink(path);
  CHECK(!qsee_node::Prepare(path, getuid(), getgid()));
  if (fails) return 1;
  puts("qsee_node: ok");
  return 0;
}
