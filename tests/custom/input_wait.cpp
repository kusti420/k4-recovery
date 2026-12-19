// Dim time and input timeout are independent: a short "Dim screen" value
// dims early but recovery still waits the stock 120 s before a timeout.
#include "../../recovery_ui/include/recovery_ui/input_wait.h"
#include <cassert>
#include <vector>
using namespace input_wait;
struct Run { int timeout_at = -1; std::vector<int> dims; };
static Run Simulate(int dim) {
  Run r;
  int idle = 0, last = -1;
  while (true) {
    const int w = NextWakeSec(idle, dim);
    assert(w > 0);
    idle += w;
    if (DimDue(idle, dim, last)) { r.dims.push_back(idle); last = idle; }
    if (TimedOut(idle)) { r.timeout_at = idle; return r; }
  }
}
int main() {
  for (int dim : {0, 5, 15, 30, 60, 120, 300, 600}) {
    Run r = Simulate(dim);
    assert(r.timeout_at == kTimeoutSec);  // never shortened, never lengthened
    for (size_t i = 0; i < r.dims.size(); ++i) assert(r.dims[i] == dim * static_cast<int>(i + 1));
    if (dim == 0 || dim > kTimeoutSec) assert(r.dims.empty());
  }
  Run r = Simulate(15);
  assert(r.dims.size() >= 2 && r.dims[0] == 15 && r.dims[1] == 30);
  // With USB the wait goes on after 120 s; the dim steps keep their spacing.
  assert(NextWakeSec(120, 15) == 15);
  assert(NextWakeSec(120, 0) == 120);
  assert(NextWakeSec(120, 300) == 120);
  assert(DimDue(300, 300, -1));
}
