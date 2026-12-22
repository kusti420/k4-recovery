#include "menu_rows.h"
#include <map>
#include <vector>
// Included by screen_ui.cpp. Drawing and input share the same 1080 x 2400 layout.
// All methods run under updateMutex.
#include "recovery_ui/custom_settings.h"
static constexpr int kActivityTop = 1970;
// Rows the console card covers (with its shadow): redrawn every console frame.
static constexpr int kConsoleTop = 400, kConsoleBottom = 1950;
// Sub pages: content starts below the header; back arrow box.
static constexpr int kPageTop = 420;
static constexpr int kBackX = 24, kBackY = 215, kBackSize = 120;
// Console button in the Activity panel (bottom right), also its touch target.
static constexpr int kConsoleX = 700, kConsoleY = 2238, kConsoleW = 280, kConsoleH = 64;
inline bool InConsoleButton(int x, int y) {
  return x >= kConsoleX && x <= kConsoleX + kConsoleW && y >= kConsoleY && y <= kConsoleY + kConsoleH;
}
static std::string FitMiddle(const std::string& s, int cols);
static std::string FitEnd(const std::string& s, int cols);
bool ScreenRecoveryUI::HasDashboard() const {
  return show_text && !fastbootd_logo_enabled_ && menu_ && menu_->IsDashboard() &&
         ScreenWidth() == 1080 && ScreenHeight() == 2400 && tiles_ && title_ && fish_;
}

// Sub pages (menus, confirmations, logs, install progress) share the dashboard
// frame when the same sprites loaded. Otherwise the stock layout stays.
bool ScreenRecoveryUI::Styled() const {
  return !fastbootd_logo_enabled_ && ScreenWidth() == 1080 && ScreenHeight() == 2400 && tiles_ &&
         title_ && fish_;
}

// The status bar's minute, or -1 while the clock is hidden (clock_fix.h): a
// change of either redraws the bar.
static long ClockStamp() {
  return custom_settings::ClockKnown(custom_settings::Current().zone) ? static_cast<long>(wall_now() / 60) : -1;
}

void ScreenRecoveryUI::DrawStatusBar() {
  time_t t = wall_now();
  tm local{};
  localtime_r(&t, &local);
  char clock[12]{};
  // No clock rather than a wrong one: the time or the phone's zone is unknown.
  // The buffer stamp describes the ink, even if the minute rolls over
  // during painting. DrawOwedFrame compares it before resuming live flips.
  const bool visible = custom_settings::ClockKnown(custom_settings::Current().zone);
  drawn_minute_ = visible ? static_cast<long>(t / 60) : -1;
  if (visible) {
    strftime(clock, sizeof(clock), custom_settings::Current().clock24 ? "%H:%M" : "%I:%M %p", &local);
    if (!custom_settings::Current().clock24 && clock[0] == '0') clock[0] = ' ';
  }
  gr_color(255, 255, 255, 255);
  // Slots from theme.h, clear of the rounded corners (theme::StatusSafe).
  constexpr theme::Rect c = theme::kStatusClock, b = theme::kStatusBattery;
  constexpr int bx = b.x + b.w - 78;  // battery body left
  DrawTextLine(c.x, c.y, clock, true);
  DrawTextLine(b.x, b.y, std::to_string(batt_capacity_) + "%", true);
  gr_fill(bx, b.y, bx + 69, b.y + 40);
  gr_fill(bx + 72, b.y + 10, bx + 78, b.y + 30);
  gr_color(0, 0, 0, 255);
  gr_fill(bx + 5, b.y + 5, bx + 64, b.y + 35);
  gr_color(255, 255, 255, 255);
  int level = std::clamp<int>(batt_capacity_, 0, 100);
  const int fill_r = bx + 8 + 53 * level / 100;
  if (level > 1) gr_fill(bx + 8, b.y + 8, fill_r, b.y + 32);
  if (charging_) {
    // Charging: a lightning bolt in the body, dark on the fill, light on the empty part.
    static const int kBolt[][3] = { { 0, 6, 12 }, { 3, 4, 10 }, { 6, 2, 8 }, { 9, 0, 14 }, { 12, 5, 12 },
                                     { 15, 4, 10 }, { 18, 2, 8 }, { 21, 1, 6 } };
    const int ox = bx + 28, oy = b.y + 8;
    for (const auto& r : kBolt) {
      const int l = ox + r[1], rr = ox + r[2];
      gr_color(255, 255, 255, 255);
      if (rr > fill_r) gr_fill(std::max(l, fill_r), oy + r[0], rr, oy + r[0] + 3);
      gr_color(0, 0, 0, 255);
      if (l < fill_r) gr_fill(l, oy + r[0], std::min(rr, fill_r), oy + r[0] + 3);
    }
    gr_color(255, 255, 255, 255);
  }
  if (FishOn()) DrawFish();
}

// ---- Drawing helpers: only gr_color/gr_fill, so they cost a few hundred fills.
namespace style {
using Rgb = theme::Rgb;
constexpr Rgb kAccent{252, 58, 7}, kAccentSoft{255, 113, 74}, kGood{46, 204, 113},
    kBad{240, 52, 52}, kIdle{70, 70, 78};

using theme::Mix;
inline void Color(Rgb c, int a = 255) { gr_color(c.r, c.g, c.b, a); }

// Inset of a rounded corner of radius r on row i (0 = outer edge).
inline int Inset(int r, int i) {
  if (i >= r) return 0;
  int d = r - i;
  return r - static_cast<int>(std::sqrt(static_cast<double>(r * r - d * d)));
}

// Antialiased corner of radius r, baked once per radius (4x4 supersampled
// coverage): for row i (0 = outer edge), the first fully covered column and
// the partly covered columns before it with their coverage 1..254.
struct CornerRow { int solid; std::vector<std::pair<int, int>> part; };
inline const std::vector<CornerRow>& CornerMask(int r) {
  static std::map<int, std::vector<CornerRow>> cache;
  auto it = cache.find(r);
  if (it != cache.end()) return it->second;
  std::vector<CornerRow> rows(r);
  for (int i = 0; i < r; ++i) {
    rows[i].solid = r;
    for (int c = r - 1; c >= 0; --c) {
      int in = 0;
      for (int sy = 0; sy < 4; ++sy)
        for (int sx = 0; sx < 4; ++sx) {
          const double dx = r - (c + (sx + .5) / 4), dy = r - (i + (sy + .5) / 4);
          in += dx * dx + dy * dy <= double(r) * r;
        }
      if (in == 16) rows[i].solid = c;
      else if (in) rows[i].part.push_back({ c, in * 255 / 16 });
      else break;
    }
  }
  return cache.emplace(r, std::move(rows)).first->second;
}

// The partly covered pixels of the four corners, blended in colour c.
inline void CornerEdges(int x, int y, int w, int h, int r, int row, Rgb c, int a, bool bottom) {
  const auto& m = CornerMask(r)[row];
  const int yy = bottom ? y + h - row - 1 : y + row;
  for (auto [col, cov] : m.part) {
    Color(c, cov * a / 255);
    gr_fill(x + col, yy, x + col + 1, yy + 1);
    gr_fill(x + w - col - 1, yy, x + w - col, yy + 1);
  }
}

// Rounded rectangle with antialiased corners. With top != bottom the body is
// a vertical gradient drawn in bands of 6 rows.
inline void RoundRect(int x, int y, int w, int h, int r, Rgb top, Rgb bottom, int a = 255) {
  if (w <= 0 || h <= 0) return;
  r = std::min({ r, w / 2, h / 2 });
  for (int i = 0; i < r; ++i) {
    const int in = CornerMask(r)[i].solid;
    const Rgb ct = Mix(top, bottom, i, h), cb = Mix(top, bottom, h - i - 1, h);
    Color(ct, a);
    gr_fill(x + in, y + i, x + w - in, y + i + 1);
    Color(cb, a);
    gr_fill(x + in, y + h - i - 1, x + w - in, y + h - i);
    CornerEdges(x, y, w, h, r, i, ct, a, false);
    CornerEdges(x, y, w, h, r, i, cb, a, true);
  }
  const bool flat = top.r == bottom.r && top.g == bottom.g && top.b == bottom.b;
  for (int row = y + r; row < y + h - r; row += flat ? h : 6) {
    int end = flat ? y + h - r : std::min(row + 6, y + h - r);
    Color(Mix(top, bottom, row - y, h), a);
    gr_fill(x, row, x + w, end);
  }
}

// A rim of thickness t around a rounded rectangle, drawn as edges only so the
// body underneath is untouched.
inline void Rim(int x, int y, int w, int h, int r, int t, Rgb c, int a = 255) {
  r = std::min({ r, w / 2, h / 2 });
  t = std::min({ t, w / 2, h / 2 });
  Color(c, a);
  for (int i = 0; i < r; ++i) {
    // Outer edge antialiased from the baked corner mask.
    CornerEdges(x, y, w, h, r, i, c, a, false);
    CornerEdges(x, y, w, h, r, i, c, a, true);
    Color(c, a);
    const int out = CornerMask(r)[i].solid;
    for (int row : { y + i, y + h - i - 1 }) {
      if (i < t) {
        gr_fill(x + out, row, x + w - out, row + 1);
      } else {
        const int in = Inset(r - t, i - t) + t;
        gr_fill(x + out, row, x + in, row + 1);
        gr_fill(x + w - in, row, x + w - out, row + 1);
      }
    }
  }
  // Square corners leave the entire horizontal stroke to the straight
  // edges. Keep each pixel in one strip, even for translucent rims.
  if (t > r) {
    gr_fill(x, y + r, x + w, y + t);
    gr_fill(x, y + h - t, x + w, y + h - r);
  }
  const int start = std::max(r, t);
  gr_fill(x, y + start, x + t, y + h - start);
  gr_fill(x + w - t, y + start, x + w, y + h - start);
}

// Soft halo: a few translucent rims growing outwards.
inline void Glow(int x, int y, int w, int h, int r, Rgb c, int strength) {
  // Six 2 px rings, quadratic falloff: a soft halo without visible steps.
  for (int k = 1; k <= 6; ++k) {
    const int g = k * 2;
    if (x - g < 0 || y - g < 0 || x + w + g > 1080 || y + h + g > 2400) break;
    const int f = 7 - k;
    Rim(x - g, y - g, w + 2 * g, h + 2 * g, r + g, 2, c, strength * f * f / 36);
  }
}

// Soft drop shadow under a box: eight 1 px rows, fading and drawing in
// along the rounded corners, so the card lifts without a hard band.
inline void SoftShadow(int x, int y, int w, int h, int r) {
  for (int k = 0; k < 8 && y + h + k + 1 <= 2400; ++k) {
    gr_color(0, 0, 0, (8 - k) * (8 - k) * 110 / 64);
    const int in = r + k * 2;
    if (w - 2 * in <= 0) break;
    gr_fill(x + in, y + h + k, x + w - in, y + h + k + 1);
  }
}

// Antialiased disc: a RoundRect whose corners make the whole circle.
inline void Dot(int cx, int cy, int r, Rgb c, int a = 255) {
  if (r <= 0) return;
  RoundRect(cx - r, cy - r, 2 * r, 2 * r, r, c, c, a);
}

// Breathing factor 0..255 with a 2.4 s period.
inline int Breath(double t) {
  return static_cast<int>(127.5 + 127.5 * std::sin(t * 2 * M_PI / 2.4));
}
}  // namespace style

namespace console_layout {
constexpr int kTextX = 64, kTextR = 1028;
constexpr int kRepeatCols = 4;  // x999
inline int Columns(int width) {
  return std::max(10, (kTextR - kTextX) / std::max(1, width));
}
}  // namespace console_layout

#include "theme_draw.inc"

// Sub page backdrop: black behind the status bar and title sprites (they carry a
// black background), then a faint warm fall towards the bottom.
void ScreenRecoveryUI::DrawBackdrop() const {
  if (!theme_.is_default()) return DrawBackdropThemed(false);
  for (int y = 400; y < 2400; y += 16) {
    int t = (y - 400) * 255 / 2000;
    gr_color(t * 18 / 255, t * 10 / 255, t * 9 / 255, 255);
    gr_fill(0, y, 1080, std::min(y + 16, 2400));
  }
}

// Rounded card. kind: 0 plain, 1 selected, 2 selected during long press,
// 3 selected destructive item, 4 destructive during long press.
void ScreenRecoveryUI::DrawCard(int x, int y, int w, int h, int kind) const {
  using namespace style;
  if (!theme_.is_default()) return DrawCardThemed(x, y, w, h, kind);
  if (y + h > 2400) h = 2400 - y;
  if (w <= 0 || h <= 0) return;
  const int r = 28;
  // Drop shadow below the card.
  SoftShadow(x, y, w, h, r);
  Rgb top{ 34, 34, 38 }, bottom{ 24, 24, 27 }, rim{ 48, 48, 54 };
  if (kind == 1) top = { 62, 40, 33 }, bottom = { 44, 30, 27 }, rim = kAccent;
  if (kind == 2) top = { 0, 104, 70 }, bottom = { 0, 78, 52 }, rim = kGood;
  if (kind == 3) top = { 72, 26, 26 }, bottom = { 50, 20, 21 }, rim = kBad;
  if (kind == 4) top = { 150, 24, 24 }, bottom = { 112, 18, 18 }, rim = kBad;
  if (kind) Glow(x, y, w, h, r, rim, 90);
  RoundRect(x, y, w, h, r, top, bottom);
  Rim(x, y, w, h, r, kind ? 3 : 1, rim, kind ? 255 : 200);
  // Top highlight line for a lit edge.
  Color({ 255, 255, 255 }, kind ? 28 : 14);
  gr_fill(x + r, y + 3, x + w - r, y + 4);
  if (kind) {
    Color(rim);
    RoundRect(x + 14, y + h / 2 - std::min(36, h / 3), 8, 2 * std::min(36, h / 3), 4, rim, rim);
  }
}

// Header shared by every sub page: status bar, the Recovery title and, below
// the main menu, a back arrow at kBackX/kBackY (also its touch target).
void ScreenRecoveryUI::DrawPageHeader(bool back, bool back_selected) {
  if (!theme_.is_default()) return DrawPageHeaderThemed(back, back_selected);
  DrawStatusBar();
  const int shift = back ? kBackX + kBackSize : 0;
  if (!page_name_.empty() && mid_font_w_ && MidW(page_name_) <= 1040 - (shift + 40)) {
    // Sub page: its name as the headline in the display type (custom_display).
    gr_color(255, 255, 255, 255);
    MidT(shift + 40, 273 - mid_font_h_ / 2, page_name_);
  } else if (!page_name_.empty()) {
    // DrawPageHeadings omits this line. Keep the question visible even
    // without custom_display or when a display headline exceeds the slot.
    gr_color(255, 255, 255, 255);
    if (body_font_w_ && BW(page_name_, true) <= 1000 - shift)
      BText(shift + 40, 273 - body_font_h_ / 2, page_name_, true);
    else
      DrawTextLine(shift + 40, 273 - char_height_ / 2, page_name_, true);
  } else {
    DrawSurface(title_.get(), 0, 0, 1080 - shift, 250, shift, 146);
  }
  if (back && back_icon_) {
    // The stock selected arrow is purple; selection shows as an orange halo.
    DrawSurface(back_icon_.get(), 0, 0, std::min<int>(kBackSize, gr_get_width(back_icon_.get())),
                std::min<int>(kBackSize, gr_get_height(back_icon_.get())), kBackX, kBackY);
    if (back_selected) {
      // Halo outside the sprite box, which carries its own black background.
      style::Glow(kBackX - 6, kBackY - 6, kBackSize + 12, kBackSize + 12, 66, style::kAccent, 110);
      style::Rim(kBackX - 6, kBackY - 6, kBackSize + 12, kBackSize + 12, 66, 3, style::kAccent);
      gr_color(252, 58, 7, 255);
      gr_fill(kBackX + 34, kBackY + kBackSize + 14, kBackX + kBackSize - 34, kBackY + kBackSize + 19);
    }
  }
  // Thin rule closing the header.
  for (int i = 0; i < 6; ++i) {
    gr_color(255, 113, 74, 40 - i * 6);
    gr_fill(52 + i * 60, 398, 1028 - i * 60, 400);
  }
}

void ScreenRecoveryUI::DrawDashboard() {
  // Home art reads activity_ before the panel is drawn (the timeline rail):
  // the state of this frame, never the last one (one buffer showed the rail
  // lit, the other dark, flipping every live frame).
  activity_ = ComputeActivity();
  menu_->SetMenuHeight(9 * (MenuItemHeight() + MenuItemSpacing()));
  if (!theme_.is_default()) return DrawDashboardThemed();
  DrawStatusBar();
  DrawSurface(title_.get(), 0, 0, 1080, 250, 0, 146);
  for (int i = 0; i < 8; ++i) {
    const int x = custom::x(i), y = custom::y(i);
    if (i == menu_->selection()) {
      // The tile sprite has a black margin of 16 px; the halo sits in it.
      style::Glow(x + 16, y + 16, 442, 328, 40, style::kAccent, 120);
    }
    DrawSurface(tiles_.get(), 0, 360 * i, 474, 360, x, y);
    if (i == menu_->selection()) {
      style::Rim(x + 15, y + 15, 444, 330, 40, 3, style::kAccent);
      style::RoundRect(x + 52, y + 332, 93, 8, 4, style::kAccent, style::kAccent);
    }
  }
  DrawSampledActivity();
}

// Activity card geometry and its opaque body (gradient with the state tint baked
// into the top 90 rows), so animation frames can repaint a patch of it exactly.
static constexpr int kActX = 52, kActY = 1990, kActW = 976, kActH = 360, kActR = 40;
static constexpr int kBarX = 100, kBarY = 2192, kBarW = 880, kBarH = 26;
static constexpr int kDotX = 108, kDotY = 2051;

static style::Rgb ActivityBodyAt(int row, style::Rgb tint) {
  using namespace style;
  const int band = row - (row - kActY) % 6;
  Rgb c = Mix({ 40, 30, 30 }, { 20, 17, 19 }, band - kActY, kActH);
  if (row >= kActY + 3 && row < kActY + 93) c = Mix(c, tint, 18, 255);
  return c;
}

// Paint the card body inside [l, r) x [t, b), one fill per row, corners clipped.
static void ActivityBody(int l, int t, int r, int b, style::Rgb tint) {
  using namespace style;
  for (int row = std::max(t, kActY); row < std::min(b, kActY + kActH); ++row) {
    const int i = row - kActY, from_bottom = kActY + kActH - 1 - row;
    const int in = Inset(kActR, std::min(i, from_bottom));
    const int x0 = std::max(l, kActX + in), x1 = std::min(r, kActX + kActW - in);
    if (x1 <= x0) continue;
    Color(ActivityBodyAt(row, tint));
    gr_fill(x0, row, x1, row + 1);
  }
}

static style::Rgb ActivityTint(int state) {
  using namespace style;
  return state == 1 ? kAccent : state == 2 ? kGood : state == 3 ? kBad : kIdle;
}

ScreenRecoveryUI::Activity ScreenRecoveryUI::ComputeActivity() {
  // Never wait on a pipe or follow a symlink supplied in the temporary filesystem.
  const auto timestamp = wall_now();
  auto read_activity = [this, timestamp](const char* name) {
    char line[384]{};
    int fd = open((tmp_dir_ + name).c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd >= 0) {
      if (read(fd, line, sizeof(line) - 1) < 0) line[0] = 0;
      close(fd);
    }
    return custom::activity(line, timestamp);
  };
  auto task = read_activity("/harness.progress");
  auto push = read_activity("/adb.progress");
  bool raw = custom::prefer_push(task, push);
  const auto side = [this, timestamp] {
    char line[384]{};
    int fd = open(sideload_path_.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd >= 0) {
      if (read(fd, line, sizeof(line) - 1) < 0) line[0] = 0;
      close(fd);
    }
    return sideload_status::Parse(line, timestamp);
  }();
  // One owner for the panel (custom::PanelArbiter): its state changes only
  // when the owner or the owner's own state changes, never per pushed file.
  using Arb = custom::PanelArbiter;
  // The running operation is the machine's (operation.h), fed by the code
  // that runs it: no state is guessed from the percent or from files here.
  op_.Tick(now());
  const auto phase = op_.phase();
  const bool failed = phase == operation::Phase::kFailed || side.state == "Failed" || current_icon_ == ERROR;
  const bool install = phase == operation::Phase::kRunning || phase == operation::Phase::kDone;
  bool active[5]{};
  active[Arb::kError] = failed;
  active[Arb::kTask] = install || (!task.state.empty() && !raw);
  active[Arb::kSideload] = side.state == "Receiving" || side.state == "Waiting";
  std::string push_line;
  if (!push.state.empty())
    push_line = std::to_string(push.updated) + " " + std::to_string(push.done) + " " + push.state + " " + push.file;
  const auto pick = arbiter_.Feed(now(), active, push_line, push.done, push.state == "Running");
  // Hold the ink as well as the owner. A missing file is neither a fresh
  // Waiting event nor proof that a task completed.
  if (pick.held) return activity_;
  Activity a;
  switch (pick.owner) {
    case Arb::kError:
      if (side.state == "Failed" || phase == operation::Phase::kFailed) {
        const bool from_side = side.state == "Failed";
        a.label = !from_side && op_.kind() != operation::Kind::kInstall ? op_.detail() : "Install failed";
        a.detail = !first_error_.empty() ? first_error_
                   : !from_side ? op_.name()
                   : !side.message.empty() ? side.name + ": " + side.message : side.name;
      } else {
        a.label = "Error";
        // The first error line, not the newest line: that can be a step or
        // prompt from before the failure (ui_text.h).
        a.detail = first_error_.empty() ? "Tap for recovery logs" : first_error_;
      }
      a.state = 3;
      break;
    case Arb::kTask:
      if (phase == operation::Phase::kDone) {
        a.label = op_.kind() == operation::Kind::kInstall ? "Install complete" : op_.detail();
        a.detail = op_.name();
        a.percent = 100;
        a.show_percent = op_.measured();
        a.state = 2;
      } else if (phase == operation::Phase::kRunning) {
        a.label = op_.kind() == operation::Kind::kWipe ? "Wiping" : "Working";
        a.detail = op_.step().empty() ? "Recovery operation" : op_.step();
        a.state = 1;
        if (progressBarType == DETERMINATE || op_.percent() > 0) {
          a.percent = op_.percent();  // rises only, under 100 until the result
          a.show_percent = true;
        } else {
          a.pulse = true;
        }
      } else if (!task.state.empty()) {
        a.label = task.state;
        a.detail = task.file + "  " + std::to_string(task.done / 1048576) + "/" +
                   std::to_string(task.total / 1048576) + " MiB";
        if (task.state == "Failed" || task.state == "Stalled") {
          // A percentage replaces the headline on some themes. Show the
          // failure there, keeping the transferred bytes in the detail.
          a.state = 3;
        } else {
          a.percent = task.percent;
          a.show_percent = true;
          a.state = task.state == "Done" ? 2 : 1;
        }
      } else {
        a.label = "Done";  // held for a moment after the task file went away
        a.state = 2;
      }
      break;
    case Arb::kSideload:
      if (side.state == "Receiving") {
        a.label = "Receiving " + side.name;
        a.detail = sideload_status::ReceiveLine(side) + " from adb";
        a.percent = sideload_status::Percent(side);
        a.show_percent = true;
      } else {
        a.label = "Waiting for adb sideload from PC";
        a.detail = "On the PC run: adb sideload <file.zip>";
        a.pulse = true;
      }
      a.state = 1;
      break;
    case Arb::kPush:
      // Short: the Brutalist headline cut "ADB push  Done" at the edge.
      if (push.state == "Failed" || push.state == "Stalled") {
        a.label = push.state == "Failed" ? "Push failed" : "Push stalled";
        a.state = 3;
      } else {
        a.pulse = pick.push_running || push.state != "Done";
        a.label = a.pulse ? "Push" : "Push done";
        a.state = a.pulse ? 1 : 2;
        if (!a.pulse) a.percent = 100;
      }
      a.detail = size_text::Bytes(pick.push_bytes) + " via adb";
      break;
    case Arb::kRest: {
      // Startup: touch driver, data, then Ready. Probed twice a second. Ready
      // is one calm look for good (it used to turn into Idle at 120 s).
      const auto st = StartupState();
      a.detail = HasDashboard() ? "Tap for recovery logs" : "No active transfer";
      if (st.step < 3) {
        a.label = st.label;
        a.detail = st.detail;
        a.percent = (st.step + 1) * 25;
        a.state = 1;
      } else {
        a.label = "Ready";
        if (!st.detail.empty()) a.detail = st.detail;
        a.state = 0;
      }
      break;
    }
  }
  a.usb = android::base::GetProperty("sys.usb.state", "").find("adb") != std::string::npos;
  return a;
}

bool ScreenRecoveryUI::ActivityChanged(const Activity& a) const {
  const Activity& b = activity_;
  return a.label != b.label || a.detail != b.detail || a.percent != b.percent || a.state != b.state ||
         a.pulse != b.pulse || a.usb != b.usb || a.show_percent != b.show_percent;
}

// The parts of the Activity panel that move: the breathing dot and the bar
// (pulse or sheen). Each repaints its own patch of the opaque card body first.
void ScreenRecoveryUI::DrawActivityLive() {
  using namespace style;
  if (!theme_.is_default()) return DrawActivityLiveThemed();
  const Activity& a = activity_;
  const Rgb tint = ActivityTint(a.state);
  const double t = now();
  ActivityBody(kDotX - 18, kDotY - 18, kDotX + 18, kDotY + 18, tint);
  const int dot_a = a.state == 1 ? 110 + Breath(t) * 145 / 255 : 255;
  Dot(kDotX, kDotY, 16, tint, dot_a / 4);
  Dot(kDotX, kDotY, 9, tint, dot_a);

  ActivityBody(kBarX - 2, kBarY - 2, kBarX + kBarW + 2, kBarY + kBarH + 2, tint);
  RoundRect(kBarX, kBarY, kBarW, kBarH, kBarH / 2, { 22, 16, 16 }, { 48, 34, 32 });
  Rim(kBarX, kBarY, kBarW, kBarH, kBarH / 2, 1, { 80, 58, 52 }, 160);
  const Rgb hi = a.state == 2 ? Rgb{ 120, 240, 170 } : Rgb{ 255, 150, 90 };
  const Rgb lo = a.state == 2 ? kGood : a.state == 3 ? kBad : kAccent;
  int fill_l = kBarX, fill_w = 0;
  if (a.pulse) {
    fill_l = kBarX + static_cast<int64_t>(t * 420) % (kBarW - 200);
    fill_w = 200;
  } else if (a.percent) {
    fill_w = std::max(kBarH, kBarW * a.percent / 100);
  }
  if (!fill_w) return;
  RoundRect(fill_l, kBarY, fill_w, kBarH, kBarH / 2, hi, lo);
  if (a.state == 1 && !a.pulse && fill_w > 80) {
    // Sheen: a light band sweeping across the filled part.
    const int span = fill_w + 120;
    const int sx = fill_l - 60 + static_cast<int64_t>(t * 360) % span;
    const int l = std::max(fill_l + kBarH / 2, sx), r = std::min(fill_l + fill_w - kBarH / 2, sx + 120);
    if (r > l) {
      gr_color(255, 255, 255, 60);
      gr_fill(l, kBarY + 5, r, kBarY + kBarH - 5);
    }
  }
}

void ScreenRecoveryUI::DrawActivity() {
  if (picker_preview_) return;
  activity_ = ComputeActivity();
  DrawSampledActivity();
}

// Home art and the console background key already sampled this frame. A
// second read could put a newer panel on an older rail or under the wrong key.
void ScreenRecoveryUI::DrawSampledActivity() {
  using namespace style;
  if (picker_preview_) return;  // the theme picker's bar takes its place
  // The console covers home: its Activity sits where a sub page has it, not in
  // the home art (whose card is part of the home image).
  act_home_ = HasDashboard() && !console_open_ && !cred_open_;
  if (!theme_.is_default()) {
    if (act_home_) {
      geo_ = theme::HomeGeometry(theme_);
      act_rect_ = geo_.activity;
      act_style_ = theme_.activity;
    } else {
      act_rect_ = theme::PageActivityOf(theme_);
      act_style_ = PageStyle(theme_.activity);
    }
    DrawActivityThemed();
    if (!console_open_) DrawRain();
    return;
  }
  const Activity& a = activity_;
  const Rgb tint = ActivityTint(a.state);
  const bool selected = HasDashboard() && menu_->selection() == 8;
  const int x = kActX, y = kActY, w = kActW, h = kActH, r = kActR;

  // Card: shadow strip, halo, opaque body, state rim.
  for (int k = 0; k < 3; ++k) {
    gr_color(0, 0, 0, 90 - k * 25);
    gr_fill(x + r, y + h + k * 3, x + w - r, y + h + k * 3 + 3);
  }
  if (selected) Glow(x, y, w, h, r, kAccent, 130);
  else if (a.state) Glow(x, y, w, h, r, tint, 60);
  ActivityBody(x, y, x + w, y + h, tint);
  Rim(x, y, w, h, r, selected ? 3 : 2, selected ? kAccent : tint, a.state || selected ? 255 : 160);
  Color({ 255, 255, 255 }, 24);
  gr_fill(x + r, y + 4, x + w - r, y + 5);

  Color(kAccentSoft);
  // Body type when the default has custom_body, centred on the fixed font's line.
  auto DText = [&](int tx, int ty, const std::string& str, bool bold) {
    if (body_font_w_) BText(tx, ty + (char_height_ - body_font_h_) / 2, str, bold);
    else DrawTextLine(tx, ty, str, bold);
  };
  auto DW = [&](const std::string& str) { return body_font_w_ ? BW(str) : static_cast<int>(str.size()) * char_width_; };
  auto DFit = [&](const std::string& str, int px) { return body_font_w_ ? BFit(str, px) : FitEnd(str, px / std::max(1, char_width_)); };
  DText(140, 2034, "ACTIVITY", true);
  const std::string chip = a.usb ? "ADB on" : "ADB off";
  const int chip_w = DW(chip) + 64;
  const int chip_x = 980 - chip_w;
  RoundRect(chip_x, 2024, chip_w, 54, 27, a.usb ? Rgb{ 18, 58, 40 } : Rgb{ 44, 44, 50 },
            a.usb ? Rgb{ 14, 44, 31 } : Rgb{ 34, 34, 39 });
  Rim(chip_x, 2024, chip_w, 54, 27, 1, a.usb ? kGood : kIdle, 200);
  Dot(chip_x + 26, 2051, 6, a.usb ? kGood : Rgb{ 120, 120, 128 });
  gr_color(a.usb ? 200 : 170, a.usb ? 240 : 170, a.usb ? 215 : 176, 255);
  DText(chip_x + 42, 2034, chip, false);

  // Label big and white, percent right-aligned, detail dimmer below the bar.
  gr_color(255, 255, 255, 255);
  DText(100, 2112, DFit(a.label, (a.show_percent ? 860 : 980) - 100), true);
  if (a.show_percent) {
    const std::string pct = std::to_string(a.percent) + "%";
    Color(a.state == 2 ? kGood : kAccentSoft);
    DText(980 - DW(pct), 2112, pct, true);
  }
  DrawActivityLive();

  gr_color(150, 140, 138, 255);
  // Same baseline as the console button label beside it.
  DText(100, kConsoleY + 16, DFit(a.detail, 580), false);
  // Console button.
  RoundRect(kConsoleX, kConsoleY, kConsoleW, kConsoleH, kConsoleH / 2,
            console_open_ ? Rgb{ 90, 40, 26 } : Rgb{ 50, 40, 40 },
            console_open_ ? Rgb{ 66, 30, 20 } : Rgb{ 36, 30, 31 });
  Rim(kConsoleX, kConsoleY, kConsoleW, kConsoleH, kConsoleH / 2, console_open_ ? 2 : 1,
      console_open_ ? kAccent : Rgb{ 110, 90, 86 }, 220);
  Color(kAccentSoft);
  DText(kConsoleX + 30, kConsoleY + 16, ">_", true);
  gr_color(235, 230, 228, 255);
  DText(kConsoleX + 30 + DW(">_ "), kConsoleY + 16, "Console", false);
  if (selected) RoundRect(100, 2318, 93, 8, 4, kAccent, kAccent);
}

// Install / wipe progress with the text overlay off: our own centrepiece in
// place of the stock animation. A ring of 60 beads fills with the progress; the
// running step sits below it; indeterminate work runs a comet round the ring.
// The ring and its centre text sit on an opaque disc, so animation frames
// redraw only the ring.
void ScreenRecoveryUI::DrawHeroRing(bool live) {
  using namespace style;
  const double t = now();
  const theme::Theme& th = theme_;
  const int cx = hero_cx_, cy = hero_cy_, R = hero_r_;
  const bool determinate = progressBarType == DETERMINATE;
  // The operation's percent (rises only; 100 only with the result), not the raw scope.
  const int percent = determinate || op_.percent() > 0 ? op_.percent() : 0;
  const bool error = current_icon_ == ERROR;
  const Rgb tint = error ? th.danger : percent >= 100 ? th.ok : th.accent;
  const Rgb off = th.hero_off, lit_from = th.is_default() ? Rgb{ 255, 170, 110 } : th.accent2;
  // The full draw antialiases the static rim against the backdrop once.
  // On live flips restore only fully covered pixels. The comet and inner
  // disc are well inside this span, so no old animation survives.
  if (live) {
    const int radius = R + 60;
    const auto& mask = CornerMask(radius);
    Color(th.hero_disc);
    for (int i = 0; i < radius; ++i) {
      const int half = radius - mask[i].solid;
      for (int y : { cy - radius + i, cy + radius - i - 1 })
        gr_fill(cx - half, y, cx + half, y + 1);
    }
  } else {
    Dot(cx, cy, R + 60, th.hero_disc);
  }
  Dot(cx, cy, R - 40, th.hero_inner);
  if (th.ring_arc) {
    const int n = 150, lit = n * percent / 100, head = static_cast<int64_t>(t * 75) % n;  // 12.6 px pitch, 32 px dots: still one arc
    for (int i = 0; i < n; ++i) {
      const double a = -M_PI / 2 + 2 * M_PI * i / n;
      const int bx = cx + static_cast<int>(R * std::cos(a)), by = cy + static_cast<int>(R * std::sin(a));
      const bool on = determinate ? i < lit : !error && (head - i + n) % n < 31;
      Dot(bx, by, 16, on ? tint : off);
    }
    const std::string sub = error ? "failed" : percent >= 100 ? "finishing" : current_icon_ == ERASING ? "wiping" : "installing";
    if (determinate && !error && DrawDigits(cx, cy - 30, std::to_string(percent) + "%")) {
      Color(th.mute);
      BText(cx - BW(sub) / 2, cy + th.ring_digits.h / 2 - 10, sub, false);
      return;
    }
    const std::string big = error ? "ERROR" : determinate ? std::to_string(percent) + "%" : current_icon_ == ERASING ? "WIPING" : "WORKING";
    Color(th.ink);
    BText(cx - BW(big) / 2, cy - TCH(), big, true);
    Color(th.mute);
    BText(cx - BW(sub) / 2, cy + 20, sub, false);
    return;
  }
  const int beads = 60, lit = beads * percent / 100;
  const int head = static_cast<int64_t>(t * 30) % beads;
  for (int i = 0; i < beads; ++i) {
    const double a = -M_PI / 2 + 2 * M_PI * i / beads;
    const int bx = cx + static_cast<int>(R * std::cos(a)), by = cy + static_cast<int>(R * std::sin(a));
    if (determinate && i < lit) {
      Dot(bx, by, 14, Mix(th.hero_disc, tint, 60, 255));
      Dot(bx, by, 10, Mix(lit_from, tint, i, beads));
    } else if (!determinate && !error) {
      int d = (head - i + beads) % beads;
      Dot(bx, by, d < 12 ? 10 : 9, d < 12 ? Mix(tint, off, d, 12) : off);
    } else {
      Dot(bx, by, 9, off);
    }
  }
  Dot(cx, cy - 90, 10, tint);
  const std::string big = error ? "ERROR" : determinate ? std::to_string(percent) + "%"
                          : current_icon_ == ERASING ? "WIPING" : "WORKING";
  Color(th.ink);
  BText(cx - BW(big) / 2, cy - 30, big, true);
  const std::string sub = error ? "Failed" : percent >= 100 ? "Finishing"
                          : current_icon_ == ERASING ? "Wiping" : "Installing";
  Color(th.accent2);
  BText(cx - BW(sub) / 2, cy + 30, sub, false);
}

void ScreenRecoveryUI::DrawInstallHero() {
  activity_ = ComputeActivity();  // as DrawDashboard: this frame's state
  if (!theme_.is_default()) return DrawInstallThemed();
  DrawHeroRing();
  const int cx = 540, below = 1080 + 300;
  const bool done = op_.phase() == operation::Phase::kDone;
  std::string step = done ? "Complete" : last_step_.empty() ? "Recovery operation" : last_step_;
  step = step.substr(0, 900 / std::max(1, char_width_));
  gr_color(220, 214, 212, 255);
  DrawTextLine(cx - static_cast<int>(step.size()) * char_width_ / 2, below + 110, step, false);
  gr_color(130, 122, 120, 255);
  const std::string hint = done ? "" : "Do not power off";
  DrawTextLine(cx - static_cast<int>(hint.size()) * char_width_ / 2, below + 170, hint, false);
}

// Off with the Joel setting or a theme without fish: no sprite, no redraws.
bool ScreenRecoveryUI::FishOn() const { return fish_ && theme_.fish && custom_settings::Current().joel; }

void ScreenRecoveryUI::DrawFish() {
  // The sprite is opaque, so a frame is a plain blit.
  int frame = static_cast<int64_t>(now() * 24) % 29;
  DrawSurface(fish_.get(), 0, 128 * frame, 256, 128, 222, 12);
}

// A full draw polls external sources again. If it picked up newer content,
// the other buffer still needs a full draw before live patches can resume.
template <typename Render>
void ScreenRecoveryUI::DrawOwedFrame(Render render) {
  const Activity previous = activity_;
  const long minute = drawn_minute_;
  const auto generation = console_gen_;
  const long size = console_size_;
  const size_t rows = console_lines_.size();
  const double offset = console_px_;
  render();
  if (!ActivityChanged(previous) && minute == drawn_minute_ && size == console_size_ &&
      generation == console_gen_ && rows == console_lines_.size() && offset == console_px_)
    --full_pending_;
}

// Neither a saved background nor the untouched rows of a scrolling frame
// have the current animation phase. Refresh them before drawing console ink.
void ScreenRecoveryUI::RefreshConsoleLive() {
  if (FishOn()) DrawFish();
  if (activity_.state == 1) DrawActivityLive();
}

// One animation frame without a full redraw: fish, Activity dot and bar while
// working, and the ring on the install page while it runs indeterminate.
// Returns false when the page content changed and needs a full redraw instead.
bool ScreenRecoveryUI::DrawAnimationFrame(bool install_page) {
  // The theme picker's pages have no live parts: nothing paints over them.
  if (picker_) return anim_drew_ = false, true;
  // Rain (background animation layer): a new step is drawn as a full frame,
  // and once more for the other buffer, so no buffer keeps an older step.
  if (RainOn()) {
    const int tick = RainTick();
    if (tick != rain_seen_tick_) return rain_seen_tick_ = tick, rain_owed_ = 1, false;
    if (rain_owed_ > 0) return --rain_owed_, false;
  }
  const double t = now();
  if (t >= anim_poll_at_) {
    // Every live frame: a live part painted from a stale activity_ (a bar at the
    // old percent, a pulse that stopped) and then the full frame jumping is a
    // flash. The sources are a few small tmpfs files and one property.
    anim_poll_at_ = t;
    if (ActivityChanged(ComputeActivity())) return false;
    if (ClockStamp() != drawn_minute_) return false;
    if (console_open_ || (!install_page && theme_.activity == theme::Activity::ConsoleTail)) {
      struct stat st {};
      if (install_console_ ? installer_gen_ != console_gen_
                             : stat(console_log_.c_str(), &st) == 0 && st.st_size != console_size_)
        return false;
    }
  }
  anim_drew_ = false;
  if (FishOn()) DrawFish(), anim_drew_ = true;
  if (activity_.state == 1) DrawActivityLive(), anim_drew_ = true;
  const bool ring = theme_.install == theme::Install::Ring || theme_.install == theme::Install::Sheet;
  // The full frame runs the comet whenever the bar is not determinate (also
  // before the first progress call): so do the live frames, or it jumps.
  if (install_page && ring && progressBarType != DETERMINATE && current_icon_ != ERROR) DrawHeroRing(true), anim_drew_ = true;
  return true;
}

// Startup probe. root_ prefixes every path so the host test can fake a device.
ScreenRecoveryUI::Startup ScreenRecoveryUI::StartupState() const {
  const double t = now();
  if (t < startup_next_) return startup_cache_;
  startup_next_ = t + 0.5;
  auto exists = [this](const char* p) { return access((sys_root_ + p).c_str(), F_OK) == 0; };
  auto slurp = [this](const char* p) {
    std::string out;
    int fd = open((sys_root_ + p).c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return out;
    char buf[4096];
    ssize_t n;
    while (out.size() < 65536 && (n = read(fd, buf, sizeof(buf))) > 0) out.append(buf, n);
    close(fd);
    return out;
  };
  const double uptime = atof(slurp("/proc/uptime").c_str());
  // a52sxq touch: stm_ts on i2c 25-0049 binds late (see the probe retry in init.rc).
  const bool touch = !exists("/sys/bus/i2c/devices/25-0049") ||
                     exists("/sys/bus/i2c/devices/25-0049/driver");
  const bool data = slurp("/proc/mounts").find(" /data ") != std::string::npos;
  const bool encrypted = android::base::GetProperty("ro.crypto.state", "") == "encrypted";
  // Automount (recovery.cpp) reports "run:<step>" while it works, "done:<summary>".
  std::string mounts = slurp("/tmp/automount.status");
  while (!mounts.empty() && (mounts.back() == '\n' || mounts.back() == '\r')) mounts.pop_back();
  const bool mounting = mounts.rfind("run:", 0) == 0;
  const std::string mounted = mounts.rfind("done:", 0) == 0 ? mounts.substr(5) : "";
  Startup s;
  s.fresh = uptime < 120;
  if (!touch && uptime < 120) {
    s = { 0, "Starting: touch...", "Waiting for the touch driver", true };
  } else if (mounting && uptime < 120) {
    s = { 2, "Starting: mounts...", mounts.substr(4), true };
  } else if (!mounted.empty()) {
    s.step = 3;
    s.label = "Ready";
    s.detail = touch ? mounted : "Keys only, " + mounted;
  } else {
    // No "run:" line: nothing is mounting or decrypting now. Guessing it from
    // the uptime said "Decrypting data..." for 2 min with automount off.
    s.step = 3;
    s.label = "Ready";
    // Short and plain; the label already says Ready.
    s.detail = !touch ? "No touch - use the keys"
               : data ? "Data mounted"
               : encrypted ? "Data locked" : "Data not mounted";
  }
  startup_cache_ = s;
  return s;
}

// Console rows. One logical log line becomes one or more rows wrapped to |cols|,
// continuation rows indented (hanging indent). Kinds: see ConsoleRow.
static bool StartsWith(const std::string& s, const char* p) { return s.rfind(p, 0) == 0; }
static bool HasNoCase(const std::string& s, const char* needle) {
  const size_t n = strlen(needle);
  for (size_t i = 0; i + n <= s.size(); ++i) {
    size_t j = 0;
    while (j < n && tolower(static_cast<unsigned char>(s[i + j])) == needle[j]) ++j;
    if (j == n) return true;
  }
  return false;
}
// Kernel style "[   12.345678] " at the start of a line.
static size_t TimestampEnd(const std::string& s) {
  size_t i = 0;
  while (i < s.size() && s[i] == ' ') ++i;
  if (i >= s.size() || s[i] != '[') return 0;
  size_t j = i + 1, digits = 0;
  while (j < s.size() && s[j] == ' ') ++j;
  while (j < s.size() && (isdigit(static_cast<unsigned char>(s[j])) || s[j] == '.')) ++j, ++digits;
  if (!digits || j >= s.size() || s[j] != ']') return 0;
  ++j;
  // One separator space: the rest indents the line (installer art rows).
  if (j < s.size() && s[j] == ' ') ++j;
  return j;
}
// A long hex dump (the verifier logs the package signature, 1700+ bytes) stays
// in the log file: the console shows one short row in its place.
static void ShortenHexRuns(std::string& line) {
  constexpr size_t kLong = 64;
  for (size_t i = 0; i < line.size();) {
    size_t j = i;
    while (j < line.size() && isxdigit(static_cast<unsigned char>(line[j]))) ++j;
    if (j - i >= kLong) {
      const std::string note = "(" + std::to_string((j - i) / 2) + " bytes of hex: in the log file)";
      line.replace(i, j - i, note);
      i += note.size();
    } else {
      i = j + 1;
    }
  }
}
static int ConsoleKind(std::string& line) {
  int kind = ConsoleRow::kPlain;
  if (StartsWith(line, "E:")) kind = ConsoleRow::kError, line.erase(0, 2);
  else if (StartsWith(line, "W:")) kind = ConsoleRow::kWarn, line.erase(0, 2);
  else if (StartsWith(line, "I:")) kind = ConsoleRow::kNoise, line.erase(0, 2);
  if (kind != ConsoleRow::kPlain) return kind;
  static const char* const kSteps[] = { "Kernel check:", "Installing", "Verifying", "Patching",
                                        "Flashing", "Extracting", "Finding update", "Opening update",
                                        "Formatting", "Wiping", "Install completed", "Mounted ", "- " };
  for (const char* p : kSteps)
    if (StartsWith(line, p)) return ConsoleRow::kStep;
  if (HasNoCase(line, "error") || HasNoCase(line, "failed") || HasNoCase(line, "aborted") ||
      HasNoCase(line, "stopped this update"))
    return ConsoleRow::kError;
  if (HasNoCase(line, "warning") || HasNoCase(line, "unsafe") || HasNoCase(line, "skipping"))
    return ConsoleRow::kWarn;
  static const char* const kNoise[] = { "about to run program", "run_program:", "SELinux:", "  ",
                                        "Using drm", "=========", "*****" };
  for (const char* p : kNoise)
    if (StartsWith(line, p)) return ConsoleRow::kNoise;
  return ConsoleRow::kPlain;
}
// Installer output (ui_print) often carries ASCII art and aligned columns: a
// banner of "___", "/ _ \\", "|___ /" and rules of '*'. Such a line has no word
// of three letters; it keeps every space and is cut at the edge, never wrapped.
static bool IsArtLine(const std::string& s) {
  int run = 0;
  for (char c : s) {
    run = isalpha(static_cast<unsigned char>(c)) ? run + 1 : 0;
    if (run >= 3) return false;
  }
  return true;
}
// Splits one printed line into rows of at most |width| (first row) and
// |cont_width| (later rows) columns. Spaces inside and at the start stay as
// printed so columns line up between lines; art and over-long words are cut
// with "..." instead of wrapped.
static void BreakLine(const std::string& line, int width, int cont_width, std::vector<std::string>& out) {
  width = std::max(width, 4);
  cont_width = std::max(cont_width, 4);
  if (static_cast<int>(line.size()) <= width) {
    out.push_back(line);
    return;
  }
  if (IsArtLine(line)) {
    out.push_back(line.substr(0, width - 3) + "...");
    return;
  }
  std::string body = line;
  bool first = true;
  while (!body.empty()) {
    const int w = first ? width : cont_width;
    size_t take = std::min<size_t>(w, body.size());
    if (take < body.size()) {
      // At a space; else after a separator (prop=value, paths, snake_case),
      // so a word is only split when it has no break point at all.
      size_t sp = body.rfind(' ', take);
      if (sp == std::string::npos || sp <= take / 3) {
        sp = body.find_last_of("=/,:;_.-", take - 1);
        if (sp != std::string::npos && sp >= 3) take = sp + 1;
      } else {
        take = sp + 1;
      }
    }
    std::string row = body.substr(0, take);
    while (!row.empty() && row.back() == ' ') row.pop_back();
    out.push_back(row);
    body.erase(0, take);
    while (!body.empty() && body.front() == ' ') body.erase(0, 1);
    first = false;
  }
}
static void ParseConsole(const std::string& tail, int cols, std::vector<ConsoleRow>& out,
                         int64_t base = 0) {
  out.clear();
  cols = std::max(cols, 12);
  const int indent = 2;
  std::string prev;
  size_t prev_first = 0;
  size_t pos = 0;
  std::vector<std::string> rows;
  while (pos < tail.size()) {
    const int64_t source = base + pos;
    size_t nl = tail.find('\n', pos);
    std::string line = tail.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
    pos = nl == std::string::npos ? tail.size() : nl + 1;
    for (char& c : line)
      if (c == '\t' || c == '\r' || static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) > 126) c = ' ';
    line.erase(0, TimestampEnd(line));
    while (!line.empty() && line.back() == ' ') line.pop_back();
    if (line.empty()) continue;
    // ui_print in some installers writes each message twice on one line. A rule
    // of '*' or a symmetric piece of art is not a doubled message.
    if (line.size() >= 16 && line.size() % 2 == 0 && !IsArtLine(line) &&
        line.compare(0, line.size() / 2, line, line.size() / 2, std::string::npos) == 0)
      line.resize(line.size() / 2);
    if (line == prev && !out.empty()) {
      out[prev_first].repeat++;
      continue;
    }
    prev = line;
    std::string body = line;
    ShortenHexRuns(body);
    const uint8_t kind = static_cast<uint8_t>(ConsoleKind(body));
    // Leading spaces of plain installer output are part of its layout.
    if (kind != ConsoleRow::kPlain && kind != ConsoleRow::kNoise)
      while (!body.empty() && body.front() == ' ') body.erase(0, 1);
    if (body.find_first_not_of(' ') == std::string::npos) continue;
    prev_first = out.size();
    // Keep the same first-row width as the repeat count grows.
    rows.clear();
    BreakLine(body, cols - console_layout::kRepeatCols, cols - indent, rows);
    for (size_t i = 0; i < rows.size(); ++i) out.push_back({ rows[i], kind, i == 0, 1, source });
  }
}

// The install console's rows: every installer line as printed, in order. A
// blank line stays a blank row (the script's spacing), art keeps its columns
// and is cut, never wrapped (BreakLine); nothing is classified, merged or
// dropped. Activity owns the result.
static void InstallerRows(const std::vector<std::string>& lines, int cols,
                          std::vector<ConsoleRow>& out) {
  out.clear();
  cols = std::max(cols, 12);
  std::vector<std::string> rows;
  for (std::string line : lines) {
    for (char& c : line)
      if (static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) > 126) c = ' ';
    while (!line.empty() && line.back() == ' ') line.pop_back();
    rows.clear();
    if (line.empty()) rows.push_back("");
    else BreakLine(line, cols, cols - 2, rows);
    for (size_t i = 0; i < rows.size(); ++i) out.push_back({ rows[i], ConsoleRow::kPlain, i == 0, 1 });
  }
}

// The console card without its text; part of the cached console background.
void ScreenRecoveryUI::DrawConsoleCard() const {
  const int top = kPageTop, bottom = kActivityTop - 30;
  DrawCard(24, top - 10, 1032, bottom - top + 10, 0);
  const theme::Theme& th = theme_;
  if (!th.is_default()) style::RoundRect(24, top - 10, 1032, 70, std::min(28, th.radius), th.surface2, th.surface2);
  else style::RoundRect(24, top - 10, 1032, 70, 28, { 44, 36, 36 }, { 34, 30, 31 });
}

// What the cached console background shows: status bar, title, Activity panel.
std::string ScreenRecoveryUI::ConsoleBackgroundKey() {
  activity_ = ComputeActivity();
  const Activity& a = activity_;
  return theme_.id + "|" + std::to_string(ClockStamp()) + "|" + std::to_string(batt_capacity_) + (charging_ ? "+" : "") + "|" + a.label +
         "|" + a.detail + "|" + std::to_string(a.percent) + "|" + std::to_string(a.state) + "|" +
         (a.show_percent ? "p" : "") + (a.pulse ? "u" : "") + (a.usb ? "a" : "") + "|" + page_name_;
}

// Read the log tail when it changed (or the wrap width did) and parse it into
// console_lines_. Shared by the console page and the console-tail themes.
void ScreenRecoveryUI::ReadConsole(int cols, int line_h) {
  const double t = now();
  // The install's own output: small, rebuilt when it grows (no file, no throttle).
  if (install_console_) {
    if (!console_lines_.empty() && cols == console_cols_ && installer_gen_ == console_gen_) return;
    console_cols_ = cols;
    console_gen_ = installer_gen_;
    const size_t before = console_lines_.size();
    InstallerRows(installer_out_, cols, console_lines_);
    if (console_px_ > 0 && before && console_lines_.size() > before)
      console_px_ += static_cast<double>(console_lines_.size() - before) * line_h;
    return;
  }
  // Re-parsing up to 512 KiB costs frames: not while a finger or fling moves the
  // view; the new lines come in once it rests.
  if (!console_lines_.empty() && cols == console_cols_ && t - last_motion_t_ < 0.3) return;
  struct stat log_st {};
  const bool log_ok = stat(console_log_.c_str(), &log_st) == 0;
  if ((t >= console_read_at_ || cols != console_cols_) &&
      (!log_ok || log_st.st_size != console_size_ || console_lines_.empty() || cols != console_cols_)) {
    // A paused view belongs to a source line, not a row count. The tail
    // drops old lines as new ones arrive and each can wrap or collapse.
    int64_t anchor = -1;
    int part = 0;
    const int back = static_cast<int>(console_px_ / line_h);
    if (console_px_ > 0 && cols == console_cols_ && log_ok && log_st.st_size >= console_size_ &&
        back < static_cast<int>(console_lines_.size())) {
      const int i = static_cast<int>(console_lines_.size()) - 1 - back;
      anchor = console_lines_[i].source;
      while (part < i && !console_lines_[i - part].first) ++part;
    }
    console_cols_ = cols;
    console_read_at_ = t + 0.5;
    std::string tail;
    off_t base = 0;
    int fd = open(console_log_.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd >= 0) {
      off_t end = lseek(fd, 0, SEEK_END);
      console_size_ = end;
      off_t from = std::max<off_t>(0, end - 512 * 1024);
      lseek(fd, from, SEEK_SET);
      char buf[8192];
      ssize_t n;
      while ((n = read(fd, buf, sizeof(buf))) > 0) tail.append(buf, n);
      close(fd);
      base = from;
      if (from > 0) {
        const size_t skip = tail.find('\n') + 1;
        base += skip;
        tail.erase(0, skip);
      }
    }
    ParseConsole(tail, cols, console_lines_, base);
    if (console_lines_.empty()) console_lines_.push_back({ "(the recovery log is empty)", ConsoleRow::kNoise, true, 1 });
    if (anchor >= 0) {
      auto row = std::lower_bound(console_lines_.begin(), console_lines_.end(), anchor,
                                  [](const ConsoleRow& r, int64_t pos) { return r.source < pos; });
      if (row != console_lines_.end()) {
        while (part-- > 0 && row + 1 != console_lines_.end() && !(row + 1)->first) ++row;
        // DrawConsole clamps to the oldest retained screen if the anchor expired.
        console_px_ += (static_cast<int>(console_lines_.end() - row) - 1 - back) * line_h;
      }
    }
  }
}

// Live console: tail of the recovery log, re-read when it grows, wrapped to the
// card width. console_px_ counts pixels scrolled back from the newest row: 0
// follows new output, anything else holds the view still while lines arrive.
void ScreenRecoveryUI::DrawConsole() {
  using namespace style;
  using console_layout::kTextX;
  using console_layout::kTextR;
  const int cols = console_layout::Columns(mono_w_);
  const int line_h = std::max(1, log_layout::Pitch(mono_h_));
  console_line_h_ = line_h;
  ReadConsole(cols, line_h);
  const int top = kPageTop, bottom = kActivityTop - 30;
  const bool themed = !theme_.is_default();
  const theme::Theme& th = theme_;
  // The header, jump pill and rows must agree even on a drag past an end.
  const int area_top = top + 84, area_bottom = bottom - 24;
  const int rows = std::max(1, (area_bottom - area_top) / line_h);
  const int total = static_cast<int>(console_lines_.size());
  console_rows_ = rows;
  // A finger drag moves console_px_ 1:1, so rows shift by the part of a row it is
  // past a whole one. Newest row at the bottom.
  const double max_px = std::max(0, total - rows) * line_h;
  console_px_ = std::clamp(console_px_, 0.0, max_px);
  console_scroll_ = static_cast<int>(console_px_) / line_h;
  const int sub = static_cast<int>(console_px_) - console_scroll_ * line_h;
  // Steady: the console card is drawn only on full frames, so a breathing dot
  // showed one phase in each buffer and blinked at the flip rate (fights.cpp).
  Dot(64, top + 25, 8, console_px_ > 0 ? kIdle : kGood, 200);
  const std::string hint = std::string(console_px_ > 0 ? "Paused" : "Following") + "  Vol/Power";
  Color(kAccentSoft);
  if (themed) Color(th.accent2);
  DrawTextLine(86, top + 8, FitMiddle(console_title_, (1030 - 86 - 30) / std::max(1, char_width_) - static_cast<int>(hint.size())), true);
  // Log rows sit on the card body: every ink is lifted to 4.5:1 against it.
  const Rgb ground = themed ? Rgb{ (th.surface.r + th.surface2.r) / 2, (th.surface.g + th.surface2.g) / 2,
                                   (th.surface.b + th.surface2.b) / 2 }
                            : Rgb{ 29, 29, 32 };
  Color(theme::Readable(themed ? th.mute : Rgb{ 150, 140, 138 }, themed ? th.surface2 : Rgb{ 44, 36, 36 }));
  DrawTextLine(1030 - static_cast<int>(hint.size()) * char_width_, top + 8, hint, false);
  const int first = total - rows - console_scroll_;
  const int base = total < rows ? area_top : area_bottom - rows * line_h;
  for (int i = sub ? -1 : 0; i < rows; ++i) {
    const int idx = first + i;
    if (idx < 0 || idx >= total) continue;
    const int ly = base + i * line_h + sub;
    if (ly < area_top || ly + line_h > area_bottom + 1) continue;
    // Scrolled up: the jump pill owns the bottom rows; nothing is drawn under it.
    if (console_scroll_ > 0 && ly + line_h > area_bottom - 76 - 16 - 8) continue;
    const ConsoleRow& row = console_lines_[idx];
    // Opaque left marker per kind; continuation rows carry a thin one.
    Rgb mark{ 0, 0, 0 }, ink = themed ? th.text : Rgb{ 206, 200, 198 };
    bool bold = false;
    switch (row.kind) {
      case ConsoleRow::kError: mark = { 255, 40, 80 }; ink = { 255, 110, 140 }; break;
      case ConsoleRow::kWarn: mark = { 240, 170, 40 }; ink = { 255, 200, 110 }; break;
      case ConsoleRow::kStep: mark = kAccent; ink = kAccentSoft; bold = true; break;
      case ConsoleRow::kNoise: ink = themed ? th.mute : Rgb{ 128, 120, 120 }; break;
      default: break;
    }
    // Themed: the palette's own state colours, so light themes stay legible.
    if (themed && row.kind == ConsoleRow::kError) mark = th.danger, ink = th.danger;
    if (themed && row.kind == ConsoleRow::kWarn) mark = th.warn, ink = th.warn;
    if (themed && row.kind == ConsoleRow::kStep) mark = th.accent, ink = th.accent2;
    if (mark.r || mark.g || mark.b) {
      Color(mark);
      gr_fill(40, ly + 1, row.first ? 46 : 43, ly + line_h - 1);
    }
    Color(theme::Readable(ink, ground));
    // Wrapped rows hang under the console title (x 86), clear of the 64 px log column.
    const int indent = row.first ? 0 : 86 - kTextX;
    DrawMonoLine(kTextX + indent, ly + (line_h - mono_h_) / 2, row.text, bold);
    if (row.repeat > 1) {
      const std::string n = "x" + std::to_string(std::min(row.repeat, 999));
      // Split spare space in the reserved slot between the gap and both
      // insets. At x100 even a full first row must keep its last glyph.
      const int slot = kTextR - kTextX - (cols - console_layout::kRepeatCols) * mono_w_;
      const int label = static_cast<int>(n.size()) * mono_w_;
      const int pad = std::min(8, (slot - label) / 3);
      const int w = label + 2 * pad;
      const Rgb pill = themed ? th.track : Rgb{ 62, 54, 54 };
      RoundRect(kTextR - w, ly + 1, w, line_h - 2, (line_h - 2) / 2, pill, pill);
      gr_color(190, 182, 180, 255);
      if (themed) Color(th.text);
      DrawMonoLine(kTextR - w + pad, ly + (line_h - mono_h_) / 2, n, false);
    }
  }
  // Scroll thumb.
  if (total > rows) {
    const int track = area_bottom - area_top;
    const int h = std::max(40, track * rows / total);
    const int y = area_top + (track - h) * (total - rows - console_scroll_) / std::max(1, total - rows);
    const Rgb rail = themed ? th.track : Rgb{ 50, 44, 44 }, thumb = themed ? th.accent : kAccent;
    RoundRect(1036, area_top, 8, track, 4, rail, rail);
    RoundRect(1036, y, 8, h, 4, thumb, thumb);
  }
  // Scrolled up: a "jump to latest" pill; ShowConsole maps a tap on it to the bottom.
  console_pill_w_ = 0;
  if (console_scroll_ > 0) {
    const std::string more = "v  Jump to latest (" + std::to_string(console_scroll_) + ")";
    const int w = static_cast<int>(more.size()) * char_width_ + 56, h = 76;
    console_pill_x_ = 540 - w / 2;
    console_pill_y_ = area_bottom - h - 16;
    console_pill_w_ = w;
    console_pill_h_ = h;
    if (themed) RoundRect(console_pill_x_, console_pill_y_, w, h, h / 2, th.accent, th.accent);
    else RoundRect(console_pill_x_, console_pill_y_, w, h, h / 2, { 178, 44, 8 }, { 150, 36, 6 });
    Color(theme::Readable(theme::Readable(themed ? th.bg : Rgb{ 255, 255, 255 }, themed ? th.accent : Rgb{ 210, 48, 6 }),
                          themed ? th.accent : Rgb{ 178, 44, 8 }));
    DrawTextLine(console_pill_x_ + 28, console_pill_y_ + (h - char_height_) / 2, more, true);
  }
  if (console_open_) DrawRain();
}

// Shortens |s| to |cols| characters with "..." in the middle, so a file name keeps
// its start and its version/extension end. The fonts are ASCII only.
static std::string FitMiddle(const std::string& s, int cols) {
  if (cols <= 0) return {};
  if (static_cast<int>(s.size()) <= cols) return s;
  if (cols <= 3) return s.substr(0, cols);
  const int tail = (cols - 3) / 2, head = cols - 3 - tail;
  return s.substr(0, head) + "..." + s.substr(s.size() - tail);
}
static std::string FitEnd(const std::string& s, int cols) {
  if (cols <= 0) return {};
  if (static_cast<int>(s.size()) <= cols) return s;
  if (cols <= 3) return s.substr(0, cols);
  return s.substr(0, cols - 3) + "...";
}

// Text of one menu row inside its card (x, y, w, h); the card itself is drawn by
// DrawHighlightBar. Mount rows ("[ON]  name  /mount/point") get two lines and an
// on/off pill; every other row is one line shortened to fit.
void ScreenRecoveryUI::DrawMenuRow(int x, int y, int w, int h, const std::string& item, bool selected) const {
  using namespace style;
  const int cw = std::max(1, menu_char_width_), ch = menu_char_height_;
  const int pad = 40;
  // List rows are full-bleed: their text lines up with the headings at x 64.
  const int lpad = !theme_.is_default() && theme_.row_style == theme::RowStyle::List ? 64 - x : pad;
  const bool mount_on = item.rfind("[ON]  ", 0) == 0, mount_off = item.rfind("[  ]  ", 0) == 0;
  if (mount_on || mount_off) {
    std::string rest = item.substr(6), name, point;
    const size_t slash = rest.find('/');
    name = rest.substr(0, slash);
    if (slash != std::string::npos) point = rest.substr(slash);
    while (!name.empty() && name.back() == ' ') name.pop_back();
    const int pill_w = 112, pill_h = 52, pill_x = x + w - pad + 8 - pill_w, pill_y = y + (h - pill_h) / 2;
    const bool pal = !theme_.is_default();
    const Rgb pill = mount_on ? (pal ? theme_.ok : Rgb{ 0, 120, 78 }) : pal ? theme_.track : Rgb{ 58, 56, 62 };
    const int pill_r = pal ? std::min(theme_.radius, pill_h / 2) : pill_h / 2;  // square themes, square pills
    RoundRect(pill_x, pill_y, pill_w, pill_h, pill_r, pill, pill);
    const char* label = mount_on ? "ON" : "OFF";
    // Every ink is lifted to a readable contrast on what it sits on.
    const Rgb card = pal ? RowGround(selected ? 1 : 0) : selected ? Rgb{ 62, 40, 33 } : Rgb{ 34, 34, 38 };
    Col(theme::Readable(mount_on ? (pal ? theme_.bg : Rgb{ 255, 255, 255 }) : pal ? theme_.mute : Rgb{ 170, 166, 172 },
                        pill));
    DrawTextLine(pill_x + (pill_w - static_cast<int>(strlen(label)) * char_width_) / 2,
                 pill_y + (pill_h - char_height_) / 2, label, true);
    const int text_w = pill_x - 24 - (x + lpad);
    const int name_h = std::max(ch, body_font_w_ ? body_font_h_ : (pal ? TCH() : ch));
    const int top = y + (h - (name_h + 6 + char_height_)) / 2;
    gr_color(255, 255, 255, 255);
    if (!selected) gr_color(0xe8, 0xe4, 0xe2, 255);
    if (pal) Col(theme::Readable(selected ? theme_.ink : theme_.text, card));
    int path_y = top + name_h + 6;
    if (pal) {
      // Theme type for the volume name, as on every other row; in display type
      // the two lines are laid out by the display cell so they never touch.
      const std::string n = theme_.row_upper ? Upper(name) : name;
      if (theme_.row_display && mid_font_w_ && MidW(n) <= text_w) {
        const int block = mid_font_h_ + 2 + char_height_, nt = y + (h - block) / 2;
        MidT(x + lpad, nt, n);
        path_y = nt + mid_font_h_ + 2;
      } else {
        BText(x + lpad, top, BFit(n, text_w, TCW()), true);
      }
    } else if (body_font_w_) {
      BText(x + pad, top, BFit(name, text_w), true);
    } else {
      MenuText(x + pad, top, FitEnd(name, text_w / cw), true);
    }
    Col(theme::Readable(pal ? theme_.mute : Rgb{ 150, 142, 140 }, card));
    DrawTextLine(x + lpad, path_y, FitMiddle(point, text_w / std::max(1, char_width_)), false);
    return;
  }
  if (!theme_.is_default()) return DrawRowTextThemed(x, y, w, h, item, selected);
  if (selected) gr_color(255, 255, 255, 255);
  else gr_color(0xd8, 0xd8, 0xd8, 255);
  if (menu_rows::Package(item)) {
    const auto text = menu_rows::FitPackage(item, [&](const std::string& name) {
      return (body_font_w_ ? BW(name) : static_cast<int>(name.size()) * cw) <= w - 2 * pad;
    });
    if (body_font_w_) BText(x + pad, y + (h - body_font_h_) / 2, text, false);
    else MenuText(x + pad, y + (h - ch) / 2, text, false);
    return;
  }
  if (body_font_w_) {
    // The default's proportional body type (custom_body), same layout.
    const int ty = y + (h - body_font_h_) / 2;
    if (const size_t gap = item.find("  "); gap != std::string::npos && gap > 0) {
      const size_t v = item.find_first_not_of(' ', gap);
      if (v != std::string::npos) {
        const std::string value = item.substr(v);
        const int vw = BW(value);
        BText(x + pad, ty, BFit(item.substr(0, gap), w - 3 * pad - vw), false);
        gr_color(selected ? 255 : 0xb4, selected ? 200 : 0xae, selected ? 190 : 0xac, 255);
        BText(x + w - pad - vw, ty, value, false);
        return;
      }
    }
    BText(x + pad, ty, BFit(item, w - 2 * pad), false);
    return;
  }
  // "Label     value" rows (Settings): value right-aligned in a dimmer ink.
  if (const size_t gap = item.find("  "); gap != std::string::npos && gap > 0) {
    const size_t v = item.find_first_not_of(' ', gap);
    if (v != std::string::npos) {
      const std::string value = item.substr(v);
      const int vw = static_cast<int>(value.size()) * cw;
      MenuText(x + pad, y + (h - ch) / 2, FitEnd(item.substr(0, gap), (w - 3 * pad - vw) / cw), false);
      gr_color(selected ? 255 : 0xb4, selected ? 200 : 0xae, selected ? 190 : 0xac, 255);
      MenuText(x + w - pad - vw, y + (h - ch) / 2, value, false);
      return;
    }
  }
  MenuText(x + pad, y + (h - ch) / 2, FitMiddle(item, (w - 2 * pad) / cw), false);
}

bool ScreenRecoveryUI::DrawItemText(int x, int y, int w, int h, const std::string& item,
                                    bool selected) const {
  if (!Styled()) return false;
  DrawMenuRow(x, y, w, h, item, selected);
  return true;
}
