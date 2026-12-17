#include "../../recovery_ui/custom_home.h"
#include <cassert>
int main() {
  using namespace custom;
  for (int i=0;i<8;i++) {
    assert(hit(x(i),y(i))==i);
    assert(hit(x(i)+473,y(i)+359)==i);
    assert(hit(x(i)+474,y(i)+359)==-1);
    assert(hit(x(i),y(i)+360)==-1);
  }
  assert(hit(540,60)==-1);
  assert(hit(72,2180)==8);
  assert(activity("90 10 100 1000 Running test.zip", 91).percent==10);
  assert(activity("90 10 100 1000 Running test.zip", 111).state=="Stalled");
  assert(activity("90 100 1000 1000 Done test.zip", 111).state.empty());
  assert(activity("90 120 100 1000 Running bad",91).state.empty());
  auto push = activity("91 0 65536 65536 Running ADB", 92);
  assert(prefer_push({}, push));
  assert(!prefer_push(activity("90 10 100 1000 Running test.zip", 92), push));
  assert(prefer_push(activity("90 100 100 100 Done test.zip", 92), push));
  assert(!prefer_push({}, {}));
}
