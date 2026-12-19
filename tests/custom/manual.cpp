#include "../../recovery_ui/include/recovery_ui/manual_install.h"
#include <cassert>
#include <cstring>
#include <initializer_list>
using M = ManualInstall;
int main() {
  M policy;
  assert(!policy.active());
  // Outside a manual install every failed check stops.
  for (auto r : {M::Risk::kUnsigned, M::Risk::kWrongDevice, M::Risk::kDowngrade,
                 M::Risk::kSplDowngrade, M::Risk::kBuildTag}) {
    assert(policy.Decide(r, true) == M::Verdict::kStop);
    assert(std::strlen(M::Reason(r)) > 10);
  }
  {
    M::Selection selection(policy);
    assert(policy.active());
    // Someone at the screen: every failed check asks, never passes silently.
    for (auto r : {M::Risk::kUnsigned, M::Risk::kWrongDevice, M::Risk::kDowngrade,
                   M::Risk::kSplDowngrade, M::Risk::kBuildTag}) {
      assert(policy.Decide(r, true) == M::Verdict::kAsk);
      assert(policy.Decide(r, false) == M::Verdict::kAsk);
    }
  }
  assert(!policy.active());
  {
    M::Selection selection(policy, M::Mode::kUnattended);
    assert(policy.active());
    // PC sideload: our own-signed ROM zip for this device goes on.
    assert(policy.Decide(M::Risk::kUnsigned, true) == M::Verdict::kContinue);
    // Unsigned and not naming this device, wrong device, downgrades: stop.
    assert(policy.Decide(M::Risk::kUnsigned, false) == M::Verdict::kStop);
    assert(policy.Decide(M::Risk::kWrongDevice, false) == M::Verdict::kStop);
    assert(policy.Decide(M::Risk::kSplDowngrade, true) == M::Verdict::kStop);
    assert(policy.Decide(M::Risk::kDowngrade, true) == M::Verdict::kStop);
    assert(policy.Decide(M::Risk::kBuildTag, true) == M::Verdict::kStop);
  }
  assert(!policy.active());
}
