#include <algorithm>
#include <linux/input.h>
#include <cassert>
#include <cstdio>
#include <vector>
#include "recovery_ui/install_console.h"
#if __has_include("recovery_ui/resume_touch.h")
#include "recovery_ui/resume_touch.h"
#endif

struct Replay {
  std::vector<int> monotonic_touch_fds_{4};
  bool touch_reported_ = false, touch_saw_x_ = false, touch_saw_y_ = false;
  bool touch_path_ = false, touch_dragging_ = false, touch_finger_down_ = false;
  int touch_slot_ = 0;
  bool discard_contact_ = false, touch_screen_allowed_ = true;
  int x = 100, y = 500;
  int event([[maybe_unused]] int fd, [[maybe_unused]] input_event ev) {
#include "gate.inc"
    if (ev.type == EV_ABS) {
      if (ev.code == ABS_MT_SLOT) touch_slot_ = ev.value;
      if (!touch_slot_ && ev.code == ABS_MT_POSITION_X) x = ev.value;
      if (!touch_slot_ && ev.code == ABS_MT_POSITION_Y) y = ev.value;
      if (!touch_slot_ && ev.code == ABS_MT_TRACKING_ID) touch_finger_down_ = ev.value >= 0;
    }
    return 1;
  }
};

int main() {
  int hits = 0;
  for (int lag = 0; lag < 18; ++lag) {
    Replay ui;
    input_event ev{};
    ev.type = EV_SYN;
    ev.time.tv_sec = 334;
    ev.time.tv_usec = lag * 50000;
#ifdef K4_RESUME_TOUCH
    resume_touch::cutoff.store(336704334);
#endif
    bool open = true;
    for (int tap = 0; tap < 2; ++tap) {
      if (ui.event(4, ev)) {
        install_console::Input in;
        in.touch = in.on_button = true;
        int delta;
        auto act = install_console::Decide(open, true, in, 5, &delta);
        open = act == install_console::Act::kOpen;
        ++hits;
      }
      ev.time.tv_sec++;
    }
    assert(open);
    auto send = [&](int type, int code, int value) {
      ev.type = type; ev.code = code; ev.value = value;
      return ui.event(4, ev);
    };
    ev.time.tv_sec = 335;
    send(EV_ABS, ABS_MT_TRACKING_ID, 1);
    send(EV_ABS, ABS_MT_POSITION_X, 900);
    send(EV_ABS, ABS_MT_POSITION_Y, 2000);
    send(EV_ABS, ABS_MT_SLOT, 1);
    send(EV_ABS, ABS_MT_POSITION_X, 800);
    assert(!send(EV_SYN, SYN_REPORT, 0));
    ev.time.tv_sec = 337;
    send(EV_ABS, ABS_MT_SLOT, 0);
    send(EV_ABS, ABS_MT_POSITION_Y, 1800);
    assert(ui.x == 900 && ui.y == 1800);
    assert(!send(EV_SYN, SYN_REPORT, 0));
    send(EV_ABS, ABS_MT_TRACKING_ID, -1);
    assert(!send(EV_SYN, SYN_REPORT, 0));
    send(EV_ABS, ABS_MT_TRACKING_ID, 2);
    send(EV_ABS, ABS_MT_POSITION_Y, 900);
    assert(send(EV_SYN, SYN_REPORT, 0));
    assert(ui.x == 900 && ui.y == 900);
    ev.time.tv_sec = 335;
    assert(ui.event(5, ev));
    ev.time.tv_sec = 337;
    assert(ui.event(4, ev));
  }
  printf("%d stale switches from 36 queued taps, 36 fresh or unrelated controls accepted\n", hits);
  return hits != 0;
}
