// Included by screen_ui.cpp. Drawing and input share the same 1080 x 2400 layout.
// All methods run under updateMutex.
static constexpr int kActivityTop = 1970;
// Sub pages: content starts below the header; back arrow box.
static constexpr int kPageTop = 420;
static constexpr int kBackX = 24, kBackY = 215, kBackSize = 120;
// Console button in the Activity panel (bottom right), also its touch target.
static constexpr int kConsoleX = 700, kConsoleY = 2238, kConsoleW = 280, kConsoleH = 64;
inline bool InConsoleButton(int x, int y) {
  return x >= kConsoleX && x <= kConsoleX + kConsoleW && y >= kConsoleY && y <= kConsoleY + kConsoleH;
}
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

void ScreenRecoveryUI::DrawStatusBar() {
  time_t t = time(nullptr);
  tm local{};
  localtime_r(&t, &local);
  char clock[8]{};
  strftime(clock, sizeof(clock), "%H:%M", &local);
  gr_color(255, 255, 255, 255);
  DrawTextLine(75, 58, clock, true);
  DrawTextLine(790, 58, std::to_string(batt_capacity_) + (charging_ ? "%+" : "%"), true);
  gr_fill(928, 58, 997, 98);
  gr_fill(1000, 68, 1006, 88);
  gr_color(0, 0, 0, 255);
  gr_fill(933, 63, 992, 93);
  gr_color(255, 255, 255, 255);
  int level = std::clamp<int>(batt_capacity_, 0, 100);
  if (level > 1) gr_fill(936, 66, 936 + 53 * level / 100, 90);
  // Every styled page redraws at 24 fps, so the fish swims on sub pages too.
  int frame = static_cast<int64_t>(now() * 24) % 29;
  DrawSurface(fish_.get(), 0, 128 * frame, 256, 128, 222, 12);
}

// ---- Drawing helpers: only gr_color/gr_fill, so they cost a few hundred fills.
namespace style {
struct Rgb { int r, g, b; };
constexpr Rgb kAccent{252, 58, 7}, kAccentSoft{255, 113, 74}, kGood{46, 204, 113},
    kBad{240, 52, 52}, kIdle{70, 70, 78};

inline Rgb Mix(Rgb a, Rgb b, int t, int n) {
  return {a.r + (b.r - a.r) * t / n, a.g + (b.g - a.g) * t / n, a.b + (b.b - a.b) * t / n};
}
inline void Color(Rgb c, int a = 255) { gr_color(c.r, c.g, c.b, a); }

// Inset of a rounded corner of radius r on row i (0 = outer edge).
inline int Inset(int r, int i) {
  if (i >= r) return 0;
  int d = r - i;
  return r - static_cast<int>(std::sqrt(static_cast<double>(r * r - d * d)));
}

// Rounded rectangle. With top != bottom the body is a vertical gradient drawn in
// bands of 6 rows.
inline void RoundRect(int x, int y, int w, int h, int r, Rgb top, Rgb bottom, int a = 255) {
  if (w <= 0 || h <= 0) return;
  r = std::min({ r, w / 2, h / 2 });
  for (int i = 0; i < r; ++i) {
    int in = Inset(r, i);
    Color(Mix(top, bottom, i, h), a);
    gr_fill(x + in, y + i, x + w - in, y + i + 1);
    Color(Mix(top, bottom, h - i - 1, h), a);
    gr_fill(x + in, y + h - i - 1, x + w - in, y + h - i);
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
  Color(c, a);
  for (int i = 0; i < r; ++i) {
    int out = Inset(r, i), in = i < t ? w / 2 : Inset(r - t, i - t) + t;
    in = std::min(in, w / 2);
    if (i >= t && r - t <= 0) in = t;
    for (int row : { y + i, y + h - i - 1 }) {
      gr_fill(x + out, row, std::min(x + in, x + w / 2), row + 1);
      gr_fill(std::max(x + w - in, x + w / 2), row, x + w - out, row + 1);
    }
  }
  gr_fill(x, y + r, x + t, y + h - r);
  gr_fill(x + w - t, y + r, x + w, y + h - r);
}

// Soft halo: a few translucent rims growing outwards.
inline void Glow(int x, int y, int w, int h, int r, Rgb c, int strength) {
  for (int k = 1; k <= 4; ++k) {
    int g = k * 3;
    if (x - g < 0 || y - g < 0 || x + w + g > 1080 || y + h + g > 2400) break;
    Rim(x - g, y - g, w + 2 * g, h + 2 * g, r + g, 3, c, strength / k);
  }
}

inline void Dot(int cx, int cy, int r, Rgb c, int a = 255) {
  Color(c, a);
  for (int dy = -r; dy < r; ++dy) {
    double yy = dy + 0.5;
    int half = static_cast<int>(std::sqrt(std::max(0.0, r * r - yy * yy)) + 0.5);
    if (half > 0) gr_fill(cx - half, cy + dy, cx + half, cy + dy + 1);
  }
}

// Breathing factor 0..255 with a 2.4 s period.
inline int Breath(double t) {
  return static_cast<int>(127.5 + 127.5 * std::sin(t * 2 * M_PI / 2.4));
}
}  // namespace style

// Sub page backdrop: black behind the status bar and title sprites (they carry a
// black background), then a faint warm fall towards the bottom.
void ScreenRecoveryUI::DrawBackdrop() const {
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
  if (y + h > 2400) h = 2400 - y;
  if (w <= 0 || h <= 0) return;
  const int r = 28;
  // Drop shadow below the card.
  if (y + h + 6 <= 2400) RoundRect(x + 4, y + 6, w - 8, h, r, { 0, 0, 0 }, { 0, 0, 0 }, 150);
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
  DrawStatusBar();
  const int shift = back ? kBackX + kBackSize : 0;
  DrawSurface(title_.get(), 0, 0, 1080 - shift, 250, shift, 146);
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
  menu_->SetMenuHeight(9 * (MenuItemHeight() + MenuItemSpacing()));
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
  DrawActivity();
}

void ScreenRecoveryUI::DrawActivity() {
  using namespace style;
  // Never wait on a pipe or follow a symlink supplied in the temporary filesystem.
  const auto timestamp = time(nullptr);
  auto read_activity = [timestamp](const char* path) {
    char line[384]{};
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd >= 0) {
      if (read(fd, line, sizeof(line) - 1) < 0) line[0] = 0;
      close(fd);
    }
    return custom::activity(line, timestamp);
  };
  auto task = read_activity("/tmp/harness.progress");
  auto push = read_activity("/tmp/adb.progress");
  bool raw = custom::prefer_push(task, push);
  bool pulse = false;
  std::string label = "Idle";
  std::string detail = HasDashboard() ? "Tap for recovery logs" : "No active transfer";
  int percent = 0;
  bool show_percent = false;
  // 0 idle, 1 working, 2 done, 3 error
  int state = 0;
  if (progressBarType != EMPTY) {
    label = current_icon_ == ERASING ? "Wiping" : "Working";
    detail = last_step_.empty() ? "Recovery operation" : last_step_;
    state = 1;
    if (progressBarType == DETERMINATE) {
      percent = std::clamp(static_cast<int>((progressScopeStart + progress * progressScopeSize) * 100), 0, 100);
      show_percent = true;
      if (percent >= 100) state = 2;
    } else {
      pulse = true;
    }
  } else if (raw) {
    label = "ADB push  " + push.state;
    detail = std::to_string(push.done / 1024) + " KiB received";
    pulse = push.state == "Running";
    state = pulse ? 1 : 0;
    if (push.state == "Done") percent = 100, state = 2;
  } else if (!task.state.empty()) {
    label = task.state;
    detail = task.file + "  " + std::to_string(task.done / 1048576) + "/" +
             std::to_string(task.total / 1048576) + " MiB";
    percent = task.percent;
    show_percent = true;
    state = task.percent >= 100 || task.state == "Done" ? 2 : 1;
  } else if (current_icon_ == ERROR) {
    label = "Error";
    state = 3;
    if (!last_step_.empty()) detail = last_step_;
  } else {
    // Startup: touch driver, data, then Ready. Probed twice a second.
    const auto st = StartupState();
    if (st.step < 3) {
      label = st.label;
      detail = st.detail;
      percent = (st.step + 1) * 25;
      state = 1;
    } else if (st.fresh) {
      label = "Ready";
      detail = st.detail;
      percent = 100;
      state = 2;
    } else if (!st.detail.empty()) {
      detail = st.detail;
    }
  }
  const Rgb tint = state == 1 ? kAccent : state == 2 ? kGood : state == 3 ? kBad : kIdle;
  const bool selected = HasDashboard() && menu_->selection() == 8;
  const double t = now();
  const int breath = Breath(t);

  // Card: shadow, soft gradient, state rim with a halo while working or selected.
  const int x = 52, y = 1990, w = 976, h = 360, r = 40;
  RoundRect(x + 6, y + 10, w - 12, h - 10, r, { 0, 0, 0 }, { 0, 0, 0 }, 160);
  if (selected) Glow(x, y, w, h, r, kAccent, 130);
  else if (state) Glow(x, y, w, h, r, tint, state == 1 ? 30 + breath / 6 : 60);
  RoundRect(x, y, w, h, r, { 40, 30, 30 }, { 20, 17, 19 });
  // Faint tint wash in the upper part of the card.
  RoundRect(x + 3, y + 3, w - 6, 90, r - 3, tint, tint, 18);
  Rim(x, y, w, h, r, selected ? 3 : 2, selected ? kAccent : tint, state || selected ? 255 : 160);
  Color({ 255, 255, 255 }, 24);
  gr_fill(x + r, y + 4, x + w - r, y + 5);

  // Header: breathing status dot, ACTIVITY, ADB chip on the right.
  const int dot_a = state == 1 ? 110 + breath * 145 / 255 : 255;
  Dot(108, 2051, 16, tint, dot_a / 4);
  Dot(108, 2051, 9, tint, dot_a);
  Color(kAccentSoft);
  DrawTextLine(140, 2034, "ACTIVITY", true);
  const auto usb = android::base::GetProperty("sys.usb.state", "");
  const bool on = usb.find("adb") != std::string::npos;
  const std::string chip = on ? "ADB on" : "ADB off";
  const int chip_w = static_cast<int>(chip.size()) * char_width_ + 64;
  const int chip_x = 980 - chip_w;
  RoundRect(chip_x, 2024, chip_w, 54, 27, on ? Rgb{ 18, 58, 40 } : Rgb{ 44, 44, 50 },
            on ? Rgb{ 14, 44, 31 } : Rgb{ 34, 34, 39 });
  Rim(chip_x, 2024, chip_w, 54, 27, 1, on ? kGood : kIdle, 200);
  Dot(chip_x + 26, 2051, 6, on ? kGood : Rgb{ 120, 120, 128 });
  gr_color(on ? 200 : 170, on ? 240 : 170, on ? 215 : 176, 255);
  DrawTextLine(chip_x + 42, 2034, chip, false);

  // Label big and white, percent right-aligned, detail dimmer below the bar.
  gr_color(255, 255, 255, 255);
  DrawTextLine(100, 2112, label, true);
  if (show_percent) {
    const std::string pct = std::to_string(percent) + "%";
    Color(state == 2 ? kGood : kAccentSoft);
    DrawTextLine(980 - static_cast<int>(pct.size()) * char_width_, 2112, pct, true);
  }

  // Pill progress bar with a moving sheen.
  const int bx = 100, by = 2192, bw = 880, bh = 26;
  RoundRect(bx, by, bw, bh, bh / 2, { 22, 16, 16 }, { 48, 34, 32 });
  Rim(bx, by, bw, bh, bh / 2, 1, { 80, 58, 52 }, 160);
  const Rgb hi = state == 2 ? Rgb{ 120, 240, 170 } : Rgb{ 255, 150, 90 };
  const Rgb lo = state == 2 ? kGood : state == 3 ? kBad : kAccent;
  int fill_l = bx, fill_w = 0;
  if (pulse) {
    fill_l = bx + static_cast<int64_t>(t * 420) % (bw - 200);
    fill_w = 200;
  } else if (percent) {
    fill_w = std::max(bh, bw * percent / 100);
  }
  if (fill_w) {
    RoundRect(fill_l, by, fill_w, bh, bh / 2, hi, lo);
    if (state == 1 && !pulse && fill_w > 80) {
      // Sheen: a translucent highlight sweeping across the filled part.
      const int span = fill_w + 120;
      const int sx = fill_l - 60 + static_cast<int64_t>(t * 360) % span;
      for (int k = 0; k < 6; ++k) {
        int l = std::max(fill_l + bh / 2, sx + k * 10), rr = std::min(fill_l + fill_w - bh / 2, sx + 120 - k * 10);
        if (rr > l) {
          gr_color(255, 255, 255, 18);
          gr_fill(l, by + 4, rr, by + bh - 4);
        }
      }
    }
  }

  gr_color(150, 140, 138, 255);
  DrawTextLine(100, 2252, detail.substr(0, 580 / char_width_), false);
  // Console button.
  RoundRect(kConsoleX, kConsoleY, kConsoleW, kConsoleH, kConsoleH / 2,
            console_open_ ? Rgb{ 90, 40, 26 } : Rgb{ 50, 40, 40 },
            console_open_ ? Rgb{ 66, 30, 20 } : Rgb{ 36, 30, 31 });
  Rim(kConsoleX, kConsoleY, kConsoleW, kConsoleH, kConsoleH / 2, console_open_ ? 2 : 1,
      console_open_ ? kAccent : Rgb{ 110, 90, 86 }, 220);
  Color(kAccentSoft);
  DrawTextLine(kConsoleX + 30, kConsoleY + 16, ">_", true);
  gr_color(235, 230, 228, 255);
  DrawTextLine(kConsoleX + 30 + 3 * char_width_, kConsoleY + 16, "Console", false);
  if (selected) RoundRect(100, 2318, 93, 8, 4, kAccent, kAccent);
}

// Install / wipe progress with the text overlay off: our own centrepiece in
// place of the stock animation. A ring of 60 beads fills with the progress, the
// running step sits below it; indeterminate work runs a comet round the ring.
void ScreenRecoveryUI::DrawInstallHero() {
  using namespace style;
  const double t = now();
  const int cx = 540, cy = 1080, R = 300;
  const bool determinate = progressBarType == DETERMINATE;
  const int percent =
      determinate ? std::clamp(static_cast<int>((progressScopeStart + progress * progressScopeSize) * 100), 0, 100)
                  : 0;
  const bool error = current_icon_ == ERROR;
  const Rgb tint = error ? kBad : percent >= 100 ? kGood : kAccent;
  // Backing disc.
  Dot(cx, cy, R + 60, { 20, 15, 15 }, 255);
  Dot(cx, cy, R - 40, { 12, 10, 11 }, 255);
  const int beads = 60, lit = beads * percent / 100;
  const int head = static_cast<int64_t>(t * 30) % beads;
  for (int i = 0; i < beads; ++i) {
    const double a = -M_PI / 2 + 2 * M_PI * i / beads;
    const int bx = cx + static_cast<int>(R * std::cos(a)), by = cy + static_cast<int>(R * std::sin(a));
    if (determinate && i < lit) {
      Dot(bx, by, 16, tint, 60);
      Dot(bx, by, 10, Mix({ 255, 170, 110 }, tint, i, beads));
    } else if (!determinate && !error) {
      int d = (head - i + beads) % beads;
      int a2 = d < 12 ? 255 - d * 20 : 0;
      Dot(bx, by, 9, { 60, 44, 40 });
      if (a2) Dot(bx, by, 10, tint, a2);
    } else {
      Dot(bx, by, 9, { 60, 44, 40 });
    }
  }
  // Centre text: percent (or state), with a breathing halo dot above it.
  Dot(cx, cy - 90, 10, tint, 100 + Breath(t) * 155 / 255);
  const std::string big = error ? "ERROR" : determinate ? std::to_string(percent) + "%"
                          : current_icon_ == ERASING ? "WIPING" : "WORKING";
  gr_color(255, 255, 255, 255);
  DrawTextLine(cx - static_cast<int>(big.size()) * char_width_ / 2, cy - 30, big, true);
  const std::string sub = error ? "Failed" : percent >= 100 ? "Finishing"
                          : current_icon_ == ERASING ? "Wiping" : "Installing";
  Color(kAccentSoft);
  DrawTextLine(cx - static_cast<int>(sub.size()) * char_width_ / 2, cy + 30, sub, false);
  // Running step under the ring.
  std::string step = last_step_.empty() ? "Recovery operation" : last_step_;
  step = step.substr(0, 900 / char_width_);
  gr_color(220, 214, 212, 255);
  DrawTextLine(cx - static_cast<int>(step.size()) * char_width_ / 2, cy + R + 110, step, false);
  gr_color(130, 122, 120, 255);
  const std::string hint = "Do not power off";
  DrawTextLine(cx - static_cast<int>(hint.size()) * char_width_ / 2, cy + R + 170, hint, false);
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
  Startup s;
  s.fresh = uptime < 120;
  if (!touch && uptime < 120) {
    s = { 0, "Starting: touch...", "Waiting for the touch driver", true };
  } else if (encrypted && !data && uptime < 120) {
    s = { 1, "Decrypting data...", "Touch ready - unlocking /data", true };
  } else if (!data && uptime < 20) {
    s = { 2, "Starting: mounts...", "Touch ready - mounting partitions", true };
  } else {
    s.step = 3;
    s.label = "Ready";
    s.detail = !touch ? "No touch driver - use the keys"
               : data ? "Touch ready - data mounted"
               : encrypted ? "Touch ready - data locked" : "Touch ready";
  }
  startup_cache_ = s;
  return s;
}

// Live console: tail of the recovery log, refreshed twice a second, wrapped to
// the card width. console_scroll_ counts lines up from the newest.
void ScreenRecoveryUI::DrawConsole() {
  using namespace style;
  const double t = now();
  const int cols = std::max(10, 960 / std::max(1, char_width_));
  if (t >= console_read_at_) {
    console_read_at_ = t + 0.5;
    std::string tail;
    int fd = open(console_log_.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd >= 0) {
      off_t end = lseek(fd, 0, SEEK_END);
      off_t from = std::max<off_t>(0, end - 48 * 1024);
      lseek(fd, from, SEEK_SET);
      char buf[8192];
      ssize_t n;
      while ((n = read(fd, buf, sizeof(buf))) > 0) tail.append(buf, n);
      close(fd);
      if (from > 0) tail.erase(0, tail.find('\n') + 1);
    }
    console_lines_.clear();
    size_t pos = 0;
    while (pos < tail.size()) {
      size_t nl = tail.find('\n', pos);
      std::string line = tail.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
      pos = nl == std::string::npos ? tail.size() : nl + 1;
      for (char& c : line) if (c == '\t' || static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) > 126) c = ' ';
      do {
        console_lines_.push_back(line.substr(0, cols));
        line.erase(0, std::min<size_t>(cols, line.size()));
      } while (!line.empty());
    }
    if (console_lines_.empty()) console_lines_.push_back("(the recovery log is empty)");
  }
  const int top = kPageTop, bottom = kActivityTop - 30;
  DrawCard(24, top - 10, 1032, bottom - top + 10, 0);
  RoundRect(24, top - 10, 1032, 70, 28, { 44, 36, 36 }, { 34, 30, 31 });
  Dot(64, top + 25, 8, kGood, 100 + Breath(t) * 155 / 255);
  Color(kAccentSoft);
  DrawTextLine(86, top + 8, "CONSOLE", true);
  gr_color(150, 140, 138, 255);
  const std::string hint = "Vol: scroll  Power: close";
  DrawTextLine(1030 - static_cast<int>(hint.size()) * char_width_, top + 8, hint, false);
  const int line_h = std::max(1, char_height_ + 4);
  const int rows = std::max(1, (bottom - top - 100) / line_h);
  const int total = static_cast<int>(console_lines_.size());
  console_rows_ = rows;
  console_scroll_ = std::clamp(console_scroll_, 0, std::max(0, total - rows));
  const int first = std::max(0, total - rows - console_scroll_);
  for (int i = 0; i < rows && first + i < total; ++i) {
    const std::string& line = console_lines_[first + i];
    if (line.find("E:") != std::string::npos || line.find("rror") != std::string::npos)
      gr_color(255, 120, 110, 255);
    else if (line.find("W:") != std::string::npos || line.find("arn") != std::string::npos)
      gr_color(255, 200, 110, 255);
    else
      gr_color(206, 200, 198, 255);
    DrawTextLine(48, top + 80 + i * line_h, line, false);
  }
  // Scroll thumb.
  if (total > rows) {
    const int track = bottom - top - 110;
    const int h = std::max(40, track * rows / total);
    const int y = top + 80 + (track - h) * (total - rows - console_scroll_) / std::max(1, total - rows);
    RoundRect(1036, top + 80, 8, track, 4, { 50, 44, 44 }, { 50, 44, 44 });
    RoundRect(1036, y, 8, h, 4, kAccent, kAccent);
  }
  if (console_scroll_ > 0) {
    Color(kAccentSoft);
    const std::string more = "v " + std::to_string(console_scroll_) + " newer lines";
    DrawTextLine(540 - static_cast<int>(more.size()) * char_width_ / 2, bottom - 54, more, true);
  }
}
