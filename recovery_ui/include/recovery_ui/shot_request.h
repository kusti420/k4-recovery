#pragma once
// Device screenshots (minui/graphics.cpp): /tmp/screenshot.req is served by
// the next gr_flip. Styled pages draw only on change, so an idle page (the
// theme picker after a tap, its preview) would never flip again. The progress
// thread asks this poll at its frame rate; at most every kPollSec it checks the
// request file and, when one waits, forces one full redraw. A frame flipped in
// between already took the request (the hook unlinks it), so the check finds
// nothing and draws nothing extra.
namespace shot_request {

constexpr const char* kRequest = "/tmp/screenshot.req";
constexpr double kPollSec = 0.2;

struct Poll {
  double next = 0;
  // True when a redraw is due for a waiting request. |pending| is called at
  // most once per kPollSec (it costs a syscall on the phone).
  template <class Pending>
  bool Due(double now, Pending pending) {
    if (now < next) return false;
    next = now + kPollSec;
    return pending();
  }
};

}  // namespace shot_request
