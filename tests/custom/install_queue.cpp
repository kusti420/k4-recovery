#define CUSTOM_QUEUE_HOST_TEST
#include <cassert>
#include <cstdio>

#include "../../recovery_ui/custom_install_queue.h"
using install_queue::Queue;
int main() {
  Queue q;
  assert(q.Add("/a/rom.zip") && q.Add("/a/gapps.zip") && q.Add("/b/magisk.zip"));
  assert(!q.Add("/a/rom.zip") && !q.Add(""));
  assert(!q.MoveUp(0) && !q.MoveDown(2) && !q.MoveUp(7) && !q.Remove(3));
  assert(q.MoveDown(0));  // gapps, rom, magisk
  assert(q.MoveUp(2));    // gapps, magisk, rom
  assert((q.paths == std::vector<std::string>{"/a/gapps.zip", "/b/magisk.zip", "/a/rom.zip"}));
  assert(q.MoveUp(2) && q.MoveUp(1));  // rom, gapps, magisk
  std::vector<std::string> ran;
  assert(q.Run([&](const std::string& p) { ran.push_back(p); return true; }) == 3);
  assert((ran == std::vector<std::string>{"/a/rom.zip", "/a/gapps.zip", "/b/magisk.zip"}));
  ran.clear();
  assert(q.Run([&](const std::string& p) { ran.push_back(p); return p != "/a/gapps.zip"; }) == 1);
  assert(ran.size() == 2);  // stopped: magisk never ran
  assert(q.Remove(1) && q.paths.size() == 2 && q.paths[1] == "/b/magisk.zip");
  assert(install_queue::BaseName("/x/y.zip") == "y.zip" && install_queue::BaseName("z") == "z");

  // The picker accepts every case of .map. Keep display paths unchanged,
  // and pass the FUSE provider marker only at the install boundary.
  Queue sources;
  std::vector<std::string> expected;
  for (const char* suffix : {".map", ".maP", ".mAp", ".mAP", ".Map", ".MaP", ".MAp", ".MAP"}) {
    std::string path = std::string("/media/a b/block") + suffix;
    assert(sources.Add(path));
    expected.push_back("@" + path);
  }
  for (const char* path : {"/media/test.map.zip", "/media/test.map/rom.ZIP", "/cache/@block.zip"}) {
    assert(sources.Add(path));
    expected.push_back(path);
  }
  auto before = sources.paths;
  size_t count = 0, failures = 0;
  assert(sources.Run([&](const std::string& path) {
    if (path != expected.at(count++)) ++failures;
    return true;
  }) == expected.size());
  assert(before == sources.paths);
  printf("queue source routing: %zu mismatches in %zu entries\n", failures, count);
  return failures != 0;
}
