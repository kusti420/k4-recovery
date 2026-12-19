#define CUSTOM_QUEUE_HOST_TEST
#include <cassert>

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
}
