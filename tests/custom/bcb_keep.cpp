// Host test of bcb_keep.h: a plain recovery boot clears the BCB at start, so a
// reboot after a rejected or skipped credential (any number of tries) reaches
// Android; pending work (update, wipe) still keeps it.
#include "../../bcb_keep.h"
#include <stdio.h>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)
int main() {
  using namespace bcb_keep;
  const std::string wipe = std::string("--wipe") + "_data";
  // "adb reboot recovery" from Android: BCB "boot-recovery", recovery field "recovery\n".
  CHECK(ClearAtStart("boot-recovery", {}));
  CHECK(!Keep("boot-recovery", {}));
  CHECK(ClearAtStart("boot-recovery", {"", std::string(1, '\0')}));
  // Pending work resumes after a power loss.
  CHECK(Keep("boot-recovery", {"--update_package=/data/ota.zip"}));
  CHECK(Keep("boot-recovery", {wipe}));
  CHECK(!ClearAtStart("boot-recovery", {wipe}));
  // Other commands (fastboot, rescue, empty) are left alone.
  CHECK(!Keep("boot-fastboot", {}) && !ClearAtStart("boot-fastboot", {}));
  CHECK(!Keep("", {}) && !ClearAtStart("", {}));
  if (fails) return 1;
  puts("PASS plain recovery boot clears the BCB; pending work keeps it");
  return 0;
}
