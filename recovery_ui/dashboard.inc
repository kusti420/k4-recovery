// Included by screen_ui.cpp. Drawing and input share the same 1080 x 2400 layout.
// All methods run under updateMutex.
static constexpr int kActivityTop = 1970;
// Sub pages: content starts below the header; back arrow box.
static constexpr int kPageTop = 420;
static constexpr int kBackX = 24, kBackY = 215, kBackSize = 120;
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
  // Sub pages redraw twice a second; a still fish reads better than a jumping one.
  int frame = HasDashboard() ? static_cast<int64_t>(now() * 24) % 29 : 0;
  DrawSurface(fish_.get(), 0, 128 * frame, 256, 128, 222, 12);
}

// Rounded card in the colours of the dashboard tiles. kind: 0 plain, 1 selected,
// 2 selected during long press.
void ScreenRecoveryUI::DrawCard(int x, int y, int w, int h, int kind) const {
  if (y + h > 2400) h = 2400 - y;
  if (w <= 0 || h <= 0) return;
  const int r = std::min({ 24, w / 2, h / 2 });
  if (kind == 2) gr_color(0, 92, 60, 255);
  else if (kind == 1) gr_color(52, 40, 37, 255);
  else gr_color(27, 27, 29, 255);
  for (int i = 0; i < r; ++i) {
    int d = r - i;
    int inset = r - static_cast<int>(std::sqrt(static_cast<double>(r * r - d * d)));
    gr_fill(x + inset, y + i, x + w - inset, y + i + 1);
    gr_fill(x + inset, y + h - i - 1, x + w - inset, y + h - i);
  }
  gr_fill(x, y + r, x + w, y + h - r);
  if (kind) {
    gr_color(252, 58, 7, 255);
    gr_fill(x, y + r, x + 8, y + h - r);
  }
}

// Header shared by every sub page: status bar, the Recovery title and, below
// the main menu, a back arrow at kBackX/kBackY (also its touch target).
void ScreenRecoveryUI::DrawPageHeader(bool back, bool back_selected) {
  DrawStatusBar();
  const int shift = back ? kBackX + kBackSize : 0;
  DrawSurface(title_.get(), 0, 0, 1080 - shift, 250, shift, 146);
  if (back && back_icon_) {
    // The stock selected arrow is purple; selection shows as the orange underline.
    DrawSurface(back_icon_.get(), 0, 0, std::min<int>(kBackSize, gr_get_width(back_icon_.get())),
                std::min<int>(kBackSize, gr_get_height(back_icon_.get())), kBackX, kBackY);
    if (back_selected) {
      gr_color(252, 58, 7, 255);
      gr_fill(kBackX + 14, kBackY + kBackSize + 4, kBackX + kBackSize - 14, kBackY + kBackSize + 11);
    }
  }
}

void ScreenRecoveryUI::DrawDashboard() {
  menu_->SetMenuHeight(9 * (MenuItemHeight() + MenuItemSpacing()));
  DrawStatusBar();
  DrawSurface(title_.get(), 0, 0, 1080, 250, 0, 146);
  for (int i = 0; i < 8; ++i) {
    DrawSurface(tiles_.get(), 0, 360 * i, 474, 360, custom::x(i), custom::y(i));
    if (i == menu_->selection()) {
      gr_color(252, 58, 7, 255);
      gr_fill(custom::x(i) + 52, custom::y(i) + 334, custom::x(i) + 145, custom::y(i) + 341);
    }
  }
  DrawActivity();
}

void ScreenRecoveryUI::DrawActivity() {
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
  if (progressBarType != EMPTY) {
    label = current_icon_ == ERASING ? "Wiping" : "Working";
    detail = last_step_.empty() ? "Recovery operation" : last_step_;
    if (progressBarType == DETERMINATE) {
      percent = std::clamp(static_cast<int>((progressScopeStart + progress * progressScopeSize) * 100), 0, 100);
      label += " " + std::to_string(percent) + "%";
    }
  } else if (raw) {
    label = "ADB push  " + push.state;
    detail = std::to_string(push.done / 1024) + " KiB received";
    pulse = push.state == "Running";
    if (push.state == "Done") percent = 100;
  } else if (!task.state.empty()) {
    label = task.state + " " + std::to_string(task.percent) + "%";
    detail = task.file + "  " + std::to_string(task.done / 1048576) + "/" +
             std::to_string(task.total / 1048576) + " MiB";
    percent = task.percent;
  } else if (current_icon_ == ERROR) {
    label = "Error";
    if (!last_step_.empty()) detail = last_step_;
  }
  gr_color(38, 21, 17, 255);
  gr_fill(52, 1990, 1028, 2350);
  gr_color(255, 113, 74, 255);
  DrawTextLine(100, 2034, "ACTIVITY", true);
  gr_color(255, 255, 255, 255);
  const auto usb = android::base::GetProperty("sys.usb.state", "");
  DrawTextLine(680, 2034, usb.find("adb") != std::string::npos ? "ADB enabled" : "ADB off", false);
  DrawTextLine(100, 2115, label, true);
  DrawTextLine(100, 2260, detail.substr(0, 870 / char_width_), false);
  gr_color(78, 47, 39, 255);
  gr_fill(100, 2200, 980, 2218);
  gr_color(252, 58, 7, 255);
  if (pulse) {
    int left = 100 + static_cast<int64_t>(now() * 420) % 700;
    gr_fill(left, 2200, left + 180, 2218);
  }
  if (percent) gr_fill(100, 2200, 100 + 880 * percent / 100, 2218);
  if (HasDashboard() && menu_->selection() == 8) gr_fill(100, 2320, 193, 2327);
}
