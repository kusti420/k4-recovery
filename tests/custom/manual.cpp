#include "../../recovery_ui/include/recovery_ui/manual_install.h"
#include <cassert>
int main() {
  ManualInstall policy;
  assert(!policy.active());
  {
    ManualInstall::Selection selection(policy);
    assert(policy.active());
  }
  assert(!policy.active());
}
