// A screenshot request on a page that draws only on change (the theme picker
// after a tap, its preview) is served within kPollSec plus one frame, and the
// request file is checked at most every kPollSec. Models ScreenRecoveryUI::
// ProgressThreadLoop: the request is taken by the next flip (minui hook).
#include "../../recovery_ui/include/recovery_ui/shot_request.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

// Seconds from the request to the frame that took it; -1 = never served.
static double Serve(double frame, double asked, bool idle_page, bool poll_on, int* checks) {
  shot_request::Poll poll;
  bool req = false;
  double last_check = -1;
  *checks = 0;
  for (double t = 0; t < 10; t += frame) {
    if (!req && t >= asked && t < asked + frame) req = true;
    // A page that is still animating flips every frame on its own.
    bool flip = !idle_page;
    if (poll_on && poll.Due(t, [&] {
          if (last_check >= 0) assert(t - last_check >= shot_request::kPollSec - 1e-9);
          last_check = t;
          ++*checks;
          return req;
        }))
      flip = true;
    if (flip && req) return t - asked;
  }
  return -1;
}

int main() {
  for (double fps : { 24.0, 30.0, 50.0, 60.0 }) {
    const double frame = 1 / fps;
    for (double asked = 0.3; asked < 1.3; asked += 0.037) {
      int checks = 0;
      const double d = Serve(frame, asked, true, true, &checks);
      assert(d >= 0 && d <= shot_request::kPollSec + frame + 1e-9);
      // The stock hook alone: an idle page never flips, the request waits forever.
      assert(Serve(frame, asked, true, false, &checks) < 0);
      // A moving page is served by its own next frame.
      assert(Serve(frame, asked, false, true, &checks) <= frame + 1e-9);
    }
    int checks = 0;
    Serve(frame, 100, true, true, &checks);  // never asked: 10 s of polling
    assert(checks <= 10 / shot_request::kPollSec + 1);
  }
  puts("shot request: idle pages serve a screenshot within 200 ms + one frame");
}
