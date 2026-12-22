/*
 * Copyright (C) 2011 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "recovery_ui/screen_ui.h"
#include "recovery_ui/log_layout.h"
#include "recovery_ui/read_small.h"
#include "recovery_ui/key_nav.h"
#include "recovery_ui/theme_picker.h"
#include "recovery_ui/ui_strings.h"
#include "custom_home.h"
#include "recovery_ui/lab_request.h"
#include "recovery_ui/sideload_status.h"
#include "recovery_ui/size_text.h"
#include "menu_rows.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <aidl/android/hardware/health/BatteryStatus.h>

#include <android-base/chrono_utils.h>
#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/properties.h>
#include <android-base/stringprintf.h>
#include <android-base/strings.h>

#include <health/utils.h>
#include <healthd/BatteryMonitor.h>

#include "minui/minui.h"
#include "otautil/paths.h"
#include "recovery_ui/device.h"
#include "recovery_ui/ui.h"

enum DirectRenderManager {
    DRM_INNER,
    DRM_OUTER,
};

// Return the current time as a double (including fractions of a second).
// Monotonic: recovery sets the wall clock years forward once it reads the
// phone's time offset (clock_fix.h), and no animation or timeout may jump.
static double now() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec / 1000000000.0;
}
// Wall clock seconds for the drawing code (clock text, progress-file ages, the
// minute redraw). Host tests define it from their frame counter, so a loaded
// host never changes what a frame shows.
static time_t wall_now() {
  return time(nullptr);
}

Menu::Menu(size_t initial_selection, const DrawInterface& draw_func)
    : selection_(initial_selection), draw_funcs_(draw_func) {}

int Menu::selection() const {
  return selection_;
}

TextMenu::TextMenu(bool wrappable, size_t max_length,
                   const std::vector<std::string>& headers, const std::vector<std::string>& items,
                   size_t initial_selection, int char_height, const DrawInterface& draw_funcs)
    : Menu(initial_selection, draw_funcs),
      wrappable_(wrappable),
      calibrated_height_(false),
      max_item_length_(max_length),
      text_headers_(headers),
      char_height_(char_height) {

  size_t items_count = items.size();
  for (size_t i = 0; i < items_count; ++i) {
    text_items_.emplace_back(menu_rows::Limit(items[i], max_item_length_));
  }

  CHECK(!text_items_.empty());
}

const std::vector<std::string>& TextMenu::text_headers() const {
  return text_headers_;
}

std::string TextMenu::TextItem(size_t index) const {
  CHECK_LT(index, text_items_.size());

  return text_items_[index];
}

size_t TextMenu::MenuStart() const {
  return menu_start_;
}

size_t TextMenu::MenuEnd() const {
  return std::min(ItemsCount(), menu_start_ + max_display_items_);
}

size_t TextMenu::ItemsCount() const {
  return text_items_.size();
}

bool TextMenu::ItemsOverflow(std::string* cur_selection_str) const {
  if (ItemsCount() <= max_display_items_) {
    return false;
  }

  *cur_selection_str =
      android::base::StringPrintf("Current item: %d/%zu", selection_ + 1, ItemsCount());
  return true;
}

// TODO(xunchang) modify the function parameters to button up & down.
int TextMenu::Select(int sel) {
  CHECK_LE(ItemsCount(), static_cast<size_t>(std::numeric_limits<int>::max()));
  int count = ItemsCount();

  int min = IsMain() ? 0 : -1; // -1 is back arrow

  if (sel < min) {
    selection_ = wrappable() ? count - 1 : min;
  } else if (sel >= count) {
    selection_ = wrappable() ? min : count - 1;
  } else {
    selection_ = sel;
  }

  if (selection_ >= 0) {
    if (selection_ < menu_start_ || (offset_px_ && static_cast<size_t>(selection_) == menu_start_)) {
      menu_start_ = selection_;
      offset_px_ = 0;
    } else if (static_cast<size_t>(selection_) >= MenuEnd()) {
      menu_start_ = selection_ - max_display_items_ + 1;
      offset_px_ = 0;
    }
  }

  return selection_;
}

int TextMenu::SelectVisible(int relative_sel) {
  int sel = relative_sel;
  if (menu_start_ > 0) {
    sel += menu_start_;
  }

  return Select(sel);
}

int TextMenu::Scroll(int updown) {
  if ((updown > 0 && menu_start_ + max_display_items_ < ItemsCount()) ||
      (updown < 0 && menu_start_ > 0)) {
    menu_start_ += updown;
    offset_px_ = 0;

    /* We can receive a kInvokeItem event from a different source than touch,
       like from Power button. For this reason, selection should not get out of
       the screen. Constrain it to the first or last visible item of the list */
    if (selection_ < menu_start_) {
      selection_ = menu_start_;
    } else if (selection_ >= menu_start_ + max_display_items_) {
      selection_ = menu_start_ + max_display_items_ - 1;
    }
  }
  return selection_;
}

int TextMenu::DrawHeader(int x, int y) const {
  int offset = 0;

  draw_funcs_.SetColor(UIElement::HEADER);
  offset += draw_funcs_.DrawWrappedTextLines(x, y + offset, text_headers());

  return offset;
}

bool TextMenu::ScrollPixels(int dy) {
  if (ItemsCount() <= max_display_items_ || dy == 0) return false;
  const int pitch = draw_funcs_.MenuItemPadding() * 2 + char_height_ + draw_funcs_.MenuItemSpacing();
  const size_t max_start = ItemsCount() - max_display_items_;
  const size_t old_start = menu_start_;
  const int old_px = offset_px_;
  long pos = static_cast<long>(menu_start_) * pitch + offset_px_ - dy;
  pos = std::clamp<long>(pos, 0, static_cast<long>(max_start) * pitch);
  menu_start_ = pos / pitch;
  offset_px_ = pos % pitch;
  // Keep the selection on screen, as Scroll() does, so the keys go on from here.
  if (selection_ >= 0 && static_cast<size_t>(selection_) < menu_start_ + (offset_px_ ? 1 : 0)) {
    selection_ = menu_start_ + (offset_px_ ? 1 : 0);
  } else if (selection_ >= 0 && static_cast<size_t>(selection_) >= menu_start_ + max_display_items_) {
    selection_ = menu_start_ + max_display_items_ - 1;
  }
  return menu_start_ != old_start || offset_px_ != old_px;
}

int TextMenu::DrawItems(int x, int y, int screen_width, bool long_press) const {
  int horizontal_rule_height = 8;
  int offset = 0;
  int padding = draw_funcs_.MenuItemPadding();
  int spacing = draw_funcs_.MenuItemSpacing();

  draw_funcs_.SetColor(UIElement::MENU);
  offset += horizontal_rule_height + 4;

  int item_container_offset = offset; // store it for drawing scrollbar on most top
  {
    std::string unused;
    draw_funcs_.RowsScroll(ItemsOverflow(&unused));
  }

  // A finger drag shifts the rows by offset_px_; a row cut by either edge of the
  // menu area is skipped (minui cannot clip), the next one shows up whole.
  const int pitch = padding + char_height_ + padding + spacing;
  const int area_top = y + offset, area_bottom = area_top + static_cast<int>(max_display_items_) * pitch;
  const size_t last = std::min(ItemsCount(), MenuEnd() + (offset_px_ ? 1 : 0));
  for (size_t i = MenuStart(); i < last; ++i) {
    const auto selected = i == selection();
    const int row_y = area_top + static_cast<int>(i - MenuStart()) * pitch - offset_px_;
    if (!menu_rows::Visible(row_y, pitch - spacing, area_top, area_bottom)) continue;
    offset = row_y - y;

    // Draw the highlight bar.
    draw_funcs_.SetColor(long_press ? UIElement::MENU_SEL_BG_ACTIVE
                         : selected ? UIElement::MENU_SEL_BG
                                    : UIElement::MENU_BG);

    int bar_height = padding + char_height_ + padding;
    draw_funcs_.DrawHighlightBar(padding + x, y + offset, screen_width - (padding + x) * 2, bar_height);

    draw_funcs_.SetColor(selected ? UIElement::MENU_SEL_FG : UIElement::MENU);
    if (draw_funcs_.DrawItemText(padding + x, y + offset, screen_width - (padding + x) * 2, bar_height,
                                 TextItem(i), selected))
      offset += bar_height;
    else
      offset += draw_funcs_.DrawTextLine(padding * 2 + x, y + offset, TextItem(i), false /* bold */);
    offset += spacing;
  }
  offset = std::max(offset, area_top - y + static_cast<int>(MenuEnd() - MenuStart()) * pitch);
  offset += horizontal_rule_height;

  std::string unused;
  if (ItemsOverflow(&unused)) {
    int container_height = max_display_items_ * (2 * padding + char_height_ + spacing);
    int bar_height = container_height / (text_items_.size() - max_display_items_ + 1);
    int start_y = y + item_container_offset + bar_height * menu_start_;
    draw_funcs_.SetColor(UIElement::SCROLLBAR);
    draw_funcs_.DrawScrollBar(start_y, bar_height);
  }

  return offset;
}

GraphicMenu::GraphicMenu(const GRSurface* graphic_headers,
                         const std::vector<const GRSurface*>& graphic_items,
                         size_t initial_selection, const DrawInterface& draw_funcs)
    : Menu(initial_selection, draw_funcs) {
  graphic_headers_ = graphic_headers->Clone();
  graphic_items_.reserve(graphic_items.size());
  for (const auto& item : graphic_items) {
    graphic_items_.emplace_back(item->Clone());
  }
}

// Define destructor out-of-line so that GRSurface is defined for unique_ptr.
GraphicMenu::~GraphicMenu() = default;

int GraphicMenu::Select(int sel) {
  CHECK_LE(graphic_items_.size(), static_cast<size_t>(std::numeric_limits<int>::max()));
  int count = graphic_items_.size();

  // Wraps the selection at boundary if the menu is not scrollable.
  if (sel < 0) {
    selection_ = count - 1;
  } else if (sel >= count) {
    selection_ = 0;
  } else {
    selection_ = sel;
  }

  return selection_;
}

int GraphicMenu::DrawHeader(int x, int y) const {
  draw_funcs_.SetColor(UIElement::HEADER);
  draw_funcs_.DrawTextIcon(x, y, graphic_headers_.get());
  return graphic_headers_->height;
}

int GraphicMenu::DrawItems(int x, int y, int screen_width, bool long_press) const {
  int offset = 0;

  draw_funcs_.SetColor(UIElement::MENU);
  offset += draw_funcs_.DrawHorizontalRule(y + offset) + 4;

  for (size_t i = 0; i < graphic_items_.size(); i++) {
    auto& item = graphic_items_[i];
    if (i == selection_) {
      draw_funcs_.SetColor(long_press ? UIElement::MENU_SEL_BG_ACTIVE : UIElement::MENU_SEL_BG);

      int bar_height = item->height + 4;
      draw_funcs_.DrawHighlightBar(0, y + offset - 2, screen_width, bar_height);

      // Bold white text for the selected item.
      draw_funcs_.SetColor(UIElement::MENU_SEL_FG);
    }
    draw_funcs_.DrawTextIcon(x, y + offset, item.get());
    offset += item->height;

    draw_funcs_.SetColor(UIElement::MENU);
  }
  offset += draw_funcs_.DrawHorizontalRule(y + offset);

  return offset;
}

size_t GraphicMenu::ItemsCount() const {
  return graphic_items_.size();
}

bool GraphicMenu::Validate(size_t max_width, size_t max_height, const GRSurface* graphic_headers,
                           const std::vector<const GRSurface*>& graphic_items) {
  int offset = 0;
  if (!ValidateGraphicSurface(max_width, max_height, offset, graphic_headers)) {
    return false;
  }
  offset += graphic_headers->height;

  for (const auto& item : graphic_items) {
    if (!ValidateGraphicSurface(max_width, max_height, offset, item)) {
      return false;
    }
    offset += item->height;
  }

  return true;
}

bool GraphicMenu::ValidateGraphicSurface(size_t max_width, size_t max_height, int y,
                                         const GRSurface* surface) {
  if (!surface) {
    fprintf(stderr, "Graphic surface can not be null\n");
    return false;
  }

  if (surface->pixel_bytes != 1 || surface->width != surface->row_bytes) {
    fprintf(stderr, "Invalid graphic surface, pixel bytes: %zu, width: %zu row_bytes: %zu\n",
            surface->pixel_bytes, surface->width, surface->row_bytes);
    return false;
  }

  if (surface->width > max_width || surface->height > max_height - y) {
    fprintf(stderr,
            "Graphic surface doesn't fit into the screen. width: %zu, height: %zu, max_width: %zu,"
            " max_height: %zu, vertical offset: %d\n",
            surface->width, surface->height, max_width, max_height, y);
    return false;
  }

  return true;
}

MenuDrawFunctions::MenuDrawFunctions(const DrawInterface& wrappee)
    : wrappee_(wrappee) {
}

int MenuDrawFunctions::DrawTextLine(int x, int y, const std::string& line, bool bold) const {
  gr_text(gr_menu_font(), x, y + MenuItemPadding(), line.c_str(), bold);
  return 2 * MenuItemPadding() + MenuCharHeight();
}

int MenuDrawFunctions::DrawTextLines(int x, int y, const std::vector<std::string>& lines) const {
  int offset = 0;
  for (const auto& line : lines) {
    offset += DrawTextLine(x, y + offset, line, false);
  }
  return offset;
}

int MenuDrawFunctions::DrawWrappedTextLines(int x, int y, const std::vector<std::string>& lines) const {
  const int padding = MenuItemPadding() / 2;

  // Keep symmetrical margins based on the given offset (i.e. x).
  size_t text_cols = (gr_fb_width() - x * 2) / MenuCharWidth();
  int offset = 0;
  for (const auto& line : lines) {
    size_t next_start = 0;
    while (next_start < line.size()) {
      std::string sub = line.substr(next_start, text_cols + 1);
      if (sub.size() <= text_cols) {
        next_start += sub.size();
      } else {
        // Line too long and must be wrapped to text_cols columns.
        size_t last_space = sub.find_last_of(" \t\n");
        if (last_space == std::string::npos) {
          // No space found, just draw as much as we can.
          sub.resize(text_cols);
          next_start += text_cols;
        } else {
          sub.resize(last_space);
          next_start += last_space + 1;
        }
      }
      offset += DrawTextLine(x, y + offset, sub, false) - (2 * MenuItemPadding() - padding);
    }
  }
  if (!lines.empty()) {
    offset += 2 * MenuItemPadding() - padding;
  }
  return offset;
}

constexpr int kDefaultMarginHeight = 0;
constexpr int kDefaultMarginWidth = 0;
constexpr int kDefaultAnimationFps = 30;

ScreenRecoveryUI::ScreenRecoveryUI()
    : // Text never touches the side edges (rounded panel): at least 40 px.
      margin_width_(std::max(40, android::base::GetIntProperty("ro.recovery.ui.margin_width", kDefaultMarginWidth))),
      margin_height_(
          android::base::GetIntProperty("ro.recovery.ui.margin_height", kDefaultMarginHeight)),
      animation_fps_(
          android::base::GetIntProperty("ro.recovery.ui.animation_fps", kDefaultAnimationFps)),
      density_(static_cast<float>(android::base::GetIntProperty("ro.sf.lcd_density", 160)) / 160.f),
      blank_unblank_on_init_(
          android::base::GetBoolProperty("ro.recovery.ui.blank_unblank_on_init", false)),
      current_icon_(NONE),
      current_frame_(0),
      intro_done_(false),
      progressBarType(EMPTY),
      progressScopeStart(0),
      progressScopeSize(0),
      progress(0),
      pagesIdentical(false),
      text_cols_(0),
      text_rows_(0),
      text_(nullptr),
      text_col_(0),
      text_row_(0),
      show_text(false),
      show_text_ever(false),
      file_viewer_text_(nullptr),
      stage(-1),
      max_stage(-1),
      locale_(""),
      rtl_locale_(false),
      batt_capacity_(0),
      charging_(false),
      is_graphics_available(false) {}

ScreenRecoveryUI::~ScreenRecoveryUI() {
  batt_monitor_thread_stopped_ = true;
  if (batt_monitor_thread_.joinable()) {
    batt_monitor_thread_.join();
  }

  progress_thread_stopped_ = true;
  if (progress_thread_.joinable()) {
    progress_thread_.join();
  }
  // No-op if gr_init() (via Init()) was not called or had failed.
  gr_exit();
}

const GRSurface* ScreenRecoveryUI::GetCurrentFrame() const {
  if (current_icon_ == INSTALLING_UPDATE || current_icon_ == ERASING) {
    return intro_done_ ? loop_frames_[current_frame_].get() : intro_frames_[current_frame_].get();
  }
  return error_icon_.get();
}

const GRSurface* ScreenRecoveryUI::GetCurrentText() const {
  switch (current_icon_) {
    case ERASING:
      return erasing_text_.get();
    case ERROR:
      return error_text_.get();
    case INSTALLING_UPDATE:
      return installing_text_.get();
    case NO_COMMAND:
      return no_command_text_.get();
    case NONE:
      abort();
  }
}

int ScreenRecoveryUI::PixelsFromDp(int dp) const {
  return dp * density_;
}

// Here's the intended layout:

//          | portrait    large        landscape      large
// ---------+-------------------------------------------------
//      gap |
// icon     |                   (200dp)
//      gap |    68dp      68dp             56dp      112dp
// text     |                    (14sp)
//      gap |    32dp      32dp             26dp       52dp
// progress |                     (2dp)
//      gap |

// Note that "baseline" is actually the *top* of each icon (because that's how our drawing routines
// work), so that's the more useful measurement for calling code. We use even top and bottom gaps.

enum Layout { PORTRAIT = 0, PORTRAIT_LARGE = 1, LANDSCAPE = 2, LANDSCAPE_LARGE = 3, LAYOUT_MAX };
enum Dimension { TEXT = 0, ICON = 1, DIMENSION_MAX };
static constexpr int kLayouts[LAYOUT_MAX][DIMENSION_MAX] = {
  { 32, 68 },   // PORTRAIT
  { 32, 68 },   // PORTRAIT_LARGE
  { 26, 56 },   // LANDSCAPE
  { 52, 112 },  // LANDSCAPE_LARGE
};

int ScreenRecoveryUI::GetAnimationBaseline() const {
  return GetTextBaseline() - PixelsFromDp(kLayouts[layout_][ICON]) -
         gr_get_height(loop_frames_[0].get());
}

int ScreenRecoveryUI::GetTextBaseline() const {
  return GetProgressBaseline() - PixelsFromDp(kLayouts[layout_][TEXT]) -
         gr_get_height(installing_text_.get());
}

int ScreenRecoveryUI::GetProgressBaseline() const {
  int elements_sum = gr_get_height(loop_frames_[0].get()) + PixelsFromDp(kLayouts[layout_][ICON]) +
                     gr_get_height(installing_text_.get()) + PixelsFromDp(kLayouts[layout_][TEXT]) +
                     gr_get_height(progress_bar_fill_.get());
  int bottom_gap = (ScreenHeight() - elements_sum) / 2;
  return ScreenHeight() - bottom_gap - gr_get_height(progress_bar_fill_.get());
}

// Clear the screen and draw the currently selected background icon (if any).
// Should only be called with updateMutex locked.
void ScreenRecoveryUI::draw_background_locked() {
  pagesIdentical = false;
  gr_color(0, 0, 0, 255);
  gr_clear();
  if (current_icon_ != NONE) {
    if (max_stage != -1) {
      int stage_height = gr_get_height(stage_marker_empty_.get());
      int stage_width = gr_get_width(stage_marker_empty_.get());
      int x = (ScreenWidth() - max_stage * gr_get_width(stage_marker_empty_.get())) / 2;
      int y = ScreenHeight() - stage_height - margin_height_;
      for (int i = 0; i < max_stage; ++i) {
        const auto& stage_surface = (i < stage) ? stage_marker_fill_ : stage_marker_empty_;
        DrawSurface(stage_surface.get(), 0, 0, stage_width, stage_height, x, y);
        x += stage_width;
      }
    }

    const auto& text_surface = GetCurrentText();
    int text_x = (ScreenWidth() - gr_get_width(text_surface)) / 2;
    int text_y = GetTextBaseline();
    gr_color(255, 255, 255, 255);
    DrawTextIcon(text_x, text_y, text_surface);
  }
}

// Draws the animation and progress bar (if any) on the screen. Does not flip pages. Should only be
// called with updateMutex locked.
void ScreenRecoveryUI::draw_foreground_locked() {
  if (current_icon_ != NONE) {
    const auto& frame = GetCurrentFrame();
    int frame_width = gr_get_width(frame);
    int frame_height = gr_get_height(frame);
    int frame_x = (ScreenWidth() - frame_width) / 2;
    int frame_y = GetAnimationBaseline();
    if (frame_x >= 0 && frame_y >= 0 && (frame_x + frame_width) < ScreenWidth() &&
        (frame_y + frame_height) < ScreenHeight())
      DrawSurface(frame, 0, 0, frame_width, frame_height, frame_x, frame_y);
  }

  if (progressBarType != EMPTY) {
    int width = gr_get_width(progress_bar_empty_.get());
    int height = gr_get_height(progress_bar_empty_.get());

    int progress_x = (ScreenWidth() - width) / 2;
    int progress_y = GetProgressBaseline();

    // Erase behind the progress bar (in case this was a progress-only update)
    gr_color(0, 0, 0, 255);
    DrawFill(progress_x, progress_y, width, height);

    if (progressBarType == DETERMINATE) {
      float p = progressScopeStart + progress * progressScopeSize;
      int pos = static_cast<int>(p * width);

      if (rtl_locale_) {
        // Fill the progress bar from right to left.
        if (pos > 0) {
          DrawSurface(progress_bar_fill_.get(), width - pos, 0, pos, height,
                      progress_x + width - pos, progress_y);
        }
        if (pos < width - 1) {
          DrawSurface(progress_bar_empty_.get(), 0, 0, width - pos, height, progress_x, progress_y);
        }
      } else {
        // Fill the progress bar from left to right.
        if (pos > 0) {
          DrawSurface(progress_bar_fill_.get(), 0, 0, pos, height, progress_x, progress_y);
        }
        if (pos < width - 1) {
          DrawSurface(progress_bar_empty_.get(), pos, 0, width - pos, height, progress_x + pos,
                      progress_y);
        }
      }
    }
  }
}

/* recovery dark:  #7C4DFF
   recovery light: #F890FF
   fastbootd dark: #E65100
   fastboot light: #FDD835 */
void ScreenRecoveryUI::SetColor(UIElement e) const {
  last_color_ = e;
  if (!theme_.is_default() && !fastbootd_logo_enabled_ && Styled()) {
    // Themed sub pages: text colours from the palette.
    const theme::Theme& t = theme_;
    theme::Rgb c = t.ink;
    int a = 255;
    switch (e) {
      case UIElement::INFO: c = t.mute; break;
      case UIElement::HEADER: c = t.accent2; break;
      case UIElement::MENU: c = t.text; break;
      case UIElement::MENU_SEL_FG: c = t.ink; break;
      case UIElement::LOG: c = t.text; break;
      case UIElement::MENU_BG: c = t.surface; break;
      case UIElement::MENU_SEL_BG:
      case UIElement::SCROLLBAR: c = t.accent; break;
      case UIElement::MENU_SEL_BG_ACTIVE: c = t.ok; break;
      case UIElement::BATTERY_LOW: c = t.danger; break;
      case UIElement::TEXT_FILL: c = t.bg, a = 160; break;
      default: break;
    }
    gr_color(c.r, c.g, c.b, a);
    return;
  }
  switch (e) {
    case UIElement::BATTERY_LOW:
      if (fastbootd_logo_enabled_)
        gr_color(0xfd, 0x35, 0x35, 255);
      else
        gr_color(0xc7, 0x15, 0x85, 255);
      break;
    case UIElement::INFO:
      if (fastbootd_logo_enabled_)
        gr_color(0xfd, 0xd8, 0x35, 255);
      else
        gr_color(0xff, 0x71, 0x4a, 255);
      break;
    case UIElement::HEADER:
      if (fastbootd_logo_enabled_)
        gr_color(0xfd, 0xd8,0x35, 255);
      else
        gr_color(0xff, 0x71, 0x4a, 255);
      break;
    case UIElement::MENU:
      gr_color(0xd8, 0xd8, 0xd8, 255);
      break;
    case UIElement::MENU_BG:
      if (fastbootd_logo_enabled_)
        gr_color(0xe6 * 0.20, 0x51 * 0.20, 0x00 * 0.20, 255);
      else
        gr_color(32, 32, 35, 255);
      break;
    case UIElement::MENU_SEL_BG:
    case UIElement::SCROLLBAR:
      if (fastbootd_logo_enabled_)
        gr_color(0xe6, 0x51, 0x00, 255);
      else
        gr_color(0xfc, 0x3a, 0x07, 255);
      break;
    case UIElement::MENU_SEL_BG_ACTIVE:
      gr_color(0, 156, 100, 255);
      break;
    case UIElement::MENU_SEL_FG:
      if (Styled())
        gr_color(255, 255, 255, 255);
      else if (fastbootd_logo_enabled_)
        gr_color(0, 0, 0, 255);
      else
        gr_color(0xd8, 0xd8, 0xd8, 255);
      break;
    case UIElement::LOG:
      gr_color(196, 196, 196, 255);
      break;
    case UIElement::TEXT_FILL:
      gr_color(0, 0, 0, 160);
      break;
    default:
      gr_color(255, 255, 255, 255);
      break;
  }
}

void ScreenRecoveryUI::SelectAndShowBackgroundText(const std::vector<std::string>& locales_entries,
                                                   size_t sel) {
  {
    std::lock_guard<std::mutex> lg(updateMutex);
    SetLocale(locales_entries[sel]);
  }
  std::vector<std::string> text_name = { "erasing_text", "error_text", "installing_text",
                                         "installing_security_text", "no_command_text" };
  std::unordered_map<std::string, std::unique_ptr<GRSurface>> surfaces;
  for (const auto& name : text_name) {
    auto text_image = LoadLocalizedBitmap(name);
    if (!text_image) {
      Print("Failed to load %s\n", name.c_str());
      return;
    }
    surfaces.emplace(name, std::move(text_image));
  }

  std::lock_guard<std::mutex> lg(updateMutex);
  // This diagnostic owns the front buffer until the next selection or exit.
  // Never reuse card rows from a buffer containing the locale samples.
  locale_preview_ = true;
  console_bg_key_.clear();
  gr_color(0, 0, 0, 255);
  gr_clear();

  int text_y = margin_height_;
  int text_x = margin_width_;
  int line_spacing = gr_sys_font()->char_height;  // Put some extra space between images.
  // Write the header and descriptive texts.
  SetColor(UIElement::INFO);
  std::string header = "Show background text image";
  text_y += DrawTextLine(text_x, text_y, header, true);
  std::string locale_selection = android::base::StringPrintf(
      "Current locale: %s, %zu/%zu", locales_entries[sel].c_str(), sel + 1, locales_entries.size());
  // clang-format off
  std::vector<std::string> instruction = {
    locale_selection,
    "Use volume up/down to switch locales and power to exit."
  };
  // clang-format on
  text_y += DrawWrappedTextLines(text_x, text_y, instruction);

  // Iterate through the text images and display them in order for the current locale.
  for (const auto& p : surfaces) {
    text_y += line_spacing;
    SetColor(UIElement::LOG);
    text_y += DrawTextLine(text_x, text_y, p.first, false);
    gr_color(255, 255, 255, 255);
    gr_texticon(text_x, text_y, p.second.get());
    text_y += gr_get_height(p.second.get());
  }
  // Update the whole screen.
  gr_flip();
}

void ScreenRecoveryUI::CheckBackgroundTextImages() {
  // Load a list of locales embedded in one of the resource files.
  std::vector<std::string> locales_entries = get_locales_in_png("installing_text");
  if (locales_entries.empty()) {
    Print("Failed to load locales from the resource files\n");
    return;
  }
  std::string saved_locale = locale_;
  size_t selected = 0;
  SelectAndShowBackgroundText(locales_entries, selected);

  FlushKeys();
  while (true) {
    InputEvent evt = WaitInputEvent();
    if (evt.type() == EventType::EXTRA) {
      if (evt.key() == static_cast<int>(KeyError::INTERRUPTED)) break;
    }
    if (evt.type() == EventType::KEY) {
      if (evt.key() == KEY_POWER || evt.key() == KEY_ENTER) {
        break;
      } else if (evt.key() == KEY_UP || evt.key() == KEY_VOLUMEUP) {
        selected = (selected == 0) ? locales_entries.size() - 1 : selected - 1;
        SelectAndShowBackgroundText(locales_entries, selected);
      } else if (evt.key() == KEY_DOWN || evt.key() == KEY_VOLUMEDOWN) {
        selected = (selected == locales_entries.size() - 1) ? 0 : selected + 1;
        SelectAndShowBackgroundText(locales_entries, selected);
      }
    }
  }

  std::lock_guard<std::mutex> lg(updateMutex);
  SetLocale(saved_locale);
  locale_preview_ = false;
  pagesIdentical = false;
  update_screen_locked();
}

int ScreenRecoveryUI::ScreenWidth() const {
  return gr_fb_width();
}

int ScreenRecoveryUI::ScreenHeight() const {
  return gr_fb_height();
}

void ScreenRecoveryUI::DrawSurface(const GRSurface* surface, int sx, int sy, int w, int h, int dx,
                                   int dy) const {
  gr_blit(surface, sx, sy, w, h, dx, dy);
}

int ScreenRecoveryUI::DrawHorizontalRule(int y) const {
  if (Styled()) {
    gr_color(46, 46, 50, 255);
    gr_fill(52, y + 4, ScreenWidth() - 52, y + 6);
    SetColor(last_color_);  // GraphicMenu draws the next item in the caller's colour.
    return 8;
  }
  gr_fill(0, y + 4, ScreenWidth(), y + 6);
  return 8;
}

void ScreenRecoveryUI::DrawHighlightBar(int x, int y, int width, int height) const {
  if (Styled()) {
    // Same box as the stock bar, so touch rows and key paging are unchanged.
    // A selected destructive item (format / wipe / erase) is drawn in red.
    bool danger = false;
    if (menu_ && menu_->selection() >= 0 &&
        static_cast<size_t>(menu_->selection()) < menu_->ItemsCount()) {
      std::string l = menu_->TextItem(menu_->selection());
      std::transform(l.begin(), l.end(), l.begin(), ::tolower);
      danger = l.find("format") != std::string::npos || l.find("wipe") != std::string::npos ||
               l.find("erase") != std::string::npos;
    }
    const int kind = last_color_ == UIElement::MENU_SEL_BG_ACTIVE ? 2
                     : last_color_ == UIElement::MENU_SEL_BG      ? 1
                                                                  : 0;
    if (!theme_.is_default()) DrawRowThemed(x, y, width, height, danger && kind ? kind + 2 : kind);
    else DrawCard(x, y, width, height, danger && kind ? kind + 2 : kind);
    return;
  }
  if (y + height > ScreenHeight())
    height = ScreenHeight() - y;
  gr_fill(x, y, x + width, y + height);
}

void ScreenRecoveryUI::DrawScrollBar(int y, int height) const {
  int x = ScreenWidth() - margin_width_;
  int width = 8;
  gr_fill(x - width, y, x, y + height);
}

void ScreenRecoveryUI::DrawFill(int x, int y, int w, int h) const {
  gr_fill(x, y, w, h);
}

void ScreenRecoveryUI::DrawTextIcon(int x, int y, const GRSurface* surface) const {
  gr_texticon(x, y, surface);
}

void ScreenRecoveryUI::MenuText(int x, int y, const std::string& text, bool bold) const {
  gr_text(gr_menu_font(), x, y, text.c_str(), bold);
}

void ScreenRecoveryUI::DrawMonoLine(int x, int y, const std::string& line, bool bold) const {
  gr_text(gr_sys_font(), x, y, line.c_str(), bold);
}

int ScreenRecoveryUI::DrawTextLine(int x, int y, const std::string& line, bool bold) const {
  gr_text(gr_sys_font(), x, y, line.c_str(), bold);
  return char_height_ + 4;
}

int ScreenRecoveryUI::DrawTextLines(int x, int y, const std::vector<std::string>& lines) const {
  int offset = 0;
  for (const auto& line : lines) {
    offset += DrawTextLine(x, y + offset, line, false);
  }
  return offset;
}

int ScreenRecoveryUI::DrawWrappedTextLines(int x, int y,
                                           const std::vector<std::string>& lines) const {
  // Keep symmetrical margins based on the given offset (i.e. x).
  size_t text_cols = (ScreenWidth() - x * 2) / char_width_;
  int offset = 0;
  for (const auto& line : lines) {
    size_t next_start = 0;
    while (next_start < line.size()) {
      std::string sub = line.substr(next_start, text_cols + 1);
      if (sub.size() <= text_cols) {
        next_start += sub.size();
      } else {
        // Line too long and must be wrapped to text_cols columns.
        size_t last_space = sub.find_last_of(" \t\n");
        if (last_space == std::string::npos) {
          // No space found, just draw as much as we can.
          sub.resize(text_cols);
          next_start += text_cols;
        } else {
          sub.resize(last_space);
          next_start += last_space + 1;
        }
      }
      offset += DrawTextLine(x, y + offset, sub, false);
    }
  }
  return offset;
}

void ScreenRecoveryUI::SetTitle(const std::vector<std::string>& lines) {
  title_lines_ = lines;
}

std::vector<std::string> ScreenRecoveryUI::GetMenuHelpMessage() const {
  // clang-format off
  static std::vector<std::string> REGULAR_HELP{
    "Use the volume up/down keys to navigate.",
    "Use the power key to select.",
  };
  static std::vector<std::string> LONG_PRESS_HELP{
    "Any button cycles highlight.",
    "Long-press activates.",
  };
  static const std::vector<std::string> NO_HELP = {};
  // clang-format on
  return HasTouchScreen() ? NO_HELP : HasThreeButtons() ? REGULAR_HELP : LONG_PRESS_HELP;
}

#include "dashboard.inc"
#include "credential.inc"
#include "picker.inc"
#include "home_controls.inc"
#include "menu_controls.inc"
#include "modal_controls.inc"
#include "picker_controls.inc"

// Frame-time statistics, logged at VERBOSE (Settings > Verbose log) every 30
// frames while something moves: ms spent drawing, ms inside gr_flip (the commit
// waits for vsync) and ms the input thread waited for updateMutex.
namespace {
struct FrameStats {
  int frames = 0, flips = 0, inputs = 0;
  double draw = 0, flip = 0, input_wait = 0, input_wait_max = 0, t0 = 0;
} g_fs;
double g_fs_last = 0;
}  // namespace
void ScreenRecoveryUI::TimedFlip() {
  const double a = now();
  gr_flip();
  g_fs.flip += now() - a;
  ++g_fs.flips;
  if (!lab_ui::Pending() || !LabInputReady()) return;
  if (!cred_open_ && !picker_ && !console_open_ && (page_hold_.held() || (menu_ && !ReaderWaiting()))) return;
  lab_ui::Serve(lab_ui::kRequest, lab_ui::kReply, [this] {
    lab_ui::Page page;
    page.title = page_name_;
    page_hold::PageHold<Menu>::Draw hold(page_hold_, &menu_);
    if (Styled()) {
      if (cred_open_) DescribeModal(page);
      else if (picker_) DescribePicker(page);
      else if (console_open_) DescribeConsole(page);
      else if (HasDashboard()) DescribeHome(page);
      else if (menu_) DescribeMenu(page);
      else if (page.title == "Log") {
        DescribeConsoleButton(page, theme_, false, false);
        page.controls.back().enabled = InstallPageLocked();
      }
    }
    return page.Json();
  });
}
static void LogFrames(double span) {
  LOG(VERBOSE) << android::base::StringPrintf(
      "frames: %d in %.0f ms (%.1f fps) draw %.1f ms/frame, %d flips %.1f ms each, %d moves, input wait avg %.1f max %.1f ms",
      g_fs.frames, span * 1000, g_fs.frames / std::max(span, 1e-6), g_fs.draw * 1000 / g_fs.frames, g_fs.flips,
      g_fs.flips ? g_fs.flip * 1000 / g_fs.flips : 0.0, g_fs.inputs,
      g_fs.inputs ? g_fs.input_wait * 1000 / g_fs.inputs : 0.0, g_fs.input_wait_max * 1000);
}
// Called on still frames: logs a finished window of motion.
static void FlushFrames() {
  if (g_fs.frames >= 5 && now() - g_fs_last > 0.2) {
    LogFrames(g_fs_last - g_fs.t0);
    g_fs = FrameStats{};
  }
}
static void ReportFrame(double draw_s) {
  // A window covers continuous motion only: a pause of 200 ms ends it, and a
  // window of at least 5 frames is logged then; long motion logs every 30.
  const double t = now();
  if (t - g_fs_last > 0.2) {
    if (g_fs.frames >= 5) LogFrames(g_fs_last - g_fs.t0);
    g_fs = FrameStats{};
  }
  g_fs_last = t;
  g_fs.draw += draw_s;
  if (g_fs.frames++ == 0) g_fs.t0 = t;
  if (g_fs.frames < 30) return;
  LogFrames(t - g_fs.t0);
  g_fs = FrameStats{};
}

static constexpr double kThemeBudgetMs = 60;  // a theme's full redraw on the device

bool ScreenRecoveryUI::RainFrame(const unsigned char** px, int* stride) const {
  const GRSurface* s = gr_draw_surface();
  if (!s || s->width != 1080 || s->height != 2400) return false;
  *px = s->data();
  *stride = static_cast<int>(s->row_bytes);
  return true;
}

void ScreenRecoveryUI::RainGlyph(int x, int y, int glyph) const {
  const char c[2] = { static_cast<char>('!' + glyph % 94), 0 };
  gr_text(rain_font_, x, y, c, false);
}

void ScreenRecoveryUI::TText(int x, int y, const std::string& s, bool bold) const {
  gr_text(theme_font_ ? theme_font_ : gr_sys_font(), x, y, s.c_str(), bold);
}

// ---- Themes. A theme is a directory with theme.conf and optional sprites;
// user themes in /cache override the built-in ones. See docs/THEMES.md.
static constexpr const char* kThemeDirs[] = { choice_store::kThemes, "/system/etc/recovery-themes" };
static constexpr const char* kThemeChoice = choice_store::kTheme;

static std::string ThemeDir(const std::string& id) {
  if (!theme::SafeAsset(id)) return "";
  for (const char* dir : kThemeDirs) {
    const std::string d = std::string(dir) + "/" + id;
    if (access((d + "/theme.conf").c_str(), R_OK) == 0) return d;
  }
  return "";
}


// Load and switch to a theme. Called under updateMutex. On any error the
// current theme stays and false comes back.
namespace {
// A loaded theme font is freed on every early return of LoadTheme.
struct FontFree {
  void operator()(GRFont* f) const {
    if (!f) return;
    res_free_surface(f->texture);
    free(f);
  }
};
}  // namespace

// Theme loading, frame-budget fallback and bitmap decoding can run under
// updateMutex. UiLogger calls Print on errors, which takes that same mutex.
// Write both diagnostic sinks directly, outside the UI and operation state.
template <typename... Parts>
static void UiAssetError(const Parts&... parts) {
  const int saved_errno = errno;
  std::ostringstream stream;
  (stream << ... << parts);
  const auto message = stream.str();
  android::base::KernelLogger(android::base::DEFAULT, android::base::ERROR, "recovery",
                              __FILE__, __LINE__, message.c_str());
  fprintf(stdout, "ERROR: %10s: %s\n", "recovery", message.c_str());
  errno = saved_errno;
}

// Each directory that has the theme, /cache first: a broken user copy falls
// back to the built-in one instead of the default theme.
bool ScreenRecoveryUI::LoadTheme(const std::string& id) {
  if (id.empty() || id == "default") return LoadThemeFrom(id, "");
  if (!theme::SafeAsset(id)) {
    UiAssetError("Theme ", id, " not found");
    return false;
  }
  bool found = false;
  for (const char* root : kThemeDirs) {
    const std::string dir = std::string(root) + "/" + id;
    if (access((dir + "/theme.conf").c_str(), R_OK) != 0) continue;
    found = true;
    if (LoadThemeFrom(id, dir)) return true;
  }
  if (!found) UiAssetError("Theme ", id, " not found");
  return false;
}

// Theme assets are plain files: the image and font loaders follow symlinks.
static bool PlainFile(const std::string& path) {
  struct stat st;
  return lstat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

bool ScreenRecoveryUI::LoadThemeFrom(const std::string& id, const std::string& dir) {
  theme::Theme t;
  std::unique_ptr<GRSurface> home, sel, page, title;
  std::unique_ptr<GRFont, FontFree> font, big, mid, name, body, rain;
  std::vector<int> body_left[2], body_adv[2];
  if (!id.empty() && id != "default") {
    std::string text;
    if (dir.empty() || !ReadSmall(dir + "/theme.conf", &text)) {
      UiAssetError("Theme ", id, ": ", dir, "/theme.conf unreadable");
      return false;
    }
    if (!theme::Parse(text, &t)) {
      for (const auto& e : t.errors) UiAssetError("Theme ", id, ": ", e);
      return false;
    }
    t.id = id;
    t.dir = dir;
    if (t.name.empty()) t.name = id;
    std::string why;
    if (!theme::Validate(theme::HomeGeometry(t), &why)) {
      UiAssetError("Theme ", id, ": layout: ", why);
      return false;
    }
    for (auto [name, out] : { std::pair{ &t.home_image, &home }, std::pair{ &t.home_sel_image, &sel },
                              std::pair{ &t.page_image, &page } }) {
      if (name->empty()) continue;
      if (PlainFile(dir + "/" + *name)) *out = LoadBitmap(dir + "/" + *name);
      if (!*out || (*out)->width != 1080 || (*out)->height != 2400) {
        UiAssetError("Theme ", id, ": ", *name, " missing or not 1080x2400");
        return false;
      }
    }
    if (!t.title_image.empty()) {
      if (PlainFile(dir + "/" + t.title_image)) title = LoadBitmap(dir + "/" + t.title_image);
      if (!title || title->width > 1080 || title->height > 250) {
        UiAssetError("Theme ", id, ": ", t.title_image, " missing or over 1080x250");
        return false;
      }
    }
    if (!t.font.empty()) {
      GRFont* loaded = nullptr;
      if (PlainFile(dir + "/" + t.font) && gr_init_font((dir + "/" + t.font).c_str(), &loaded) == 0) font.reset(loaded);
      if (!font || font->char_width < 8 || font->char_height < 16) {
        UiAssetError("Theme ", id, ": bad font ", t.font);
        return false;
      }
    }
    if (!t.big_font.empty()) {
      GRFont* loaded = nullptr;
      if (PlainFile(dir + "/" + t.big_font) && gr_init_font((dir + "/" + t.big_font).c_str(), &loaded) == 0) big.reset(loaded);
      if (!big || big->char_width < 8 || big->char_height < 16 || big->char_width * 8 > 1000) {
        UiAssetError("Theme ", id, ": bad big font ", t.big_font);
        return false;
      }
    }
    if (!t.rain_font.empty()) {
      GRFont* loaded = nullptr;
      if (PlainFile(dir + "/" + t.rain_font) && gr_init_font((dir + "/" + t.rain_font).c_str(), &loaded) == 0) rain.reset(loaded);
      if (!rain || rain->char_width < 8 || rain->char_height < 8 || rain->char_width > 60 || rain->char_height > 80) {
        UiAssetError("Theme ", id, ": bad rain font ", t.rain_font);
        return false;
      }
    }
    if (!t.mid_font.empty()) {
      GRFont* loaded = nullptr;
      if (PlainFile(dir + "/" + t.mid_font) && gr_init_font((dir + "/" + t.mid_font).c_str(), &loaded) == 0) mid.reset(loaded);
      if (!mid || mid->char_width < 8 || mid->char_height < 16) {
        UiAssetError("Theme ", id, ": bad mid font ", t.mid_font);
        return false;
      }
    }
    if (!t.body_font.empty()) {
      // Proportional body text: the atlas plus its advance widths, at the
      // body font's own height (layout uses the theme font's line height).
      GRFont* loaded = nullptr;
      if (PlainFile(dir + "/" + t.body_font) && gr_init_font((dir + "/" + t.body_font).c_str(), &loaded) == 0) body.reset(loaded);
      std::string metrics, base = t.body_font.substr(0, t.body_font.rfind('.'));
      if (!body || body->char_width < 8 || body->char_height < 16 ||
          (font && body->char_height != font->char_height) || !ReadSmall(dir + "/" + base + ".metrics", &metrics) ||
          !theme::ParseMetrics(metrics, body->char_width, body_left, body_adv)) {
        UiAssetError("Theme ", id, ": bad body font ", t.body_font);
        return false;
      }
    }
    if (!t.name_font.empty()) {
      GRFont* loaded = nullptr;
      if (PlainFile(dir + "/" + t.name_font) && gr_init_font((dir + "/" + t.name_font).c_str(), &loaded) == 0) name.reset(loaded);
      if (!name || name->char_width < 8 || name->char_height < 16) {
        UiAssetError("Theme ", id, ": bad name font ", t.name_font);
        return false;
      }
    }
  }
  if (id.empty() || id == "default") {
    // The default theme's display type for sub page headlines (optional).
    GRFont* loaded = nullptr;
    if (gr_init_font("custom_display", &loaded) == 0) mid.reset(loaded);
    if (mid && (mid->char_width < 8 || mid->char_height < 16)) mid.reset();
    // Its proportional body type for rows and Activity text (optional): the
    // advances come from the glyph ink, regular and bold rows of the atlas.
    loaded = nullptr;
    if (gr_init_font("custom_body", &loaded) == 0) body.reset(loaded);
    if (body && (body->char_width < 8 || body->char_height < 16)) body.reset();
    if (body) {
      const GRSurface* tex = body->texture;
      for (int r = 0; r < 2; ++r)
        theme::InkSpans(tex->data() + r * body->char_height * tex->row_bytes, static_cast<int>(tex->row_bytes),
                        body->char_width, body->char_height, &body_left[r], &body_adv[r],
                        std::max(3, body->char_height / 12));
    }
  }
  if (theme_font_) {
    res_free_surface(theme_font_->texture);
    free(theme_font_);
  }
  theme_font_w_ = font ? font->char_width : 0;
  theme_font_h_ = font ? font->char_height : 0;
  theme_font_ = font.release();
  if (big_font_) {
    res_free_surface(big_font_->texture);
    free(big_font_);
  }
  big_font_w_ = big ? big->char_width : 0;
  big_font_h_ = big ? big->char_height : 0;
  big_font_ = big.release();
  big_left_.clear(), big_adv_.clear();
  if (big_font_) {
    const GRSurface* tex = big_font_->texture;
    theme::InkSpans(tex->data(), static_cast<int>(tex->row_bytes), big_font_w_, big_font_h_, &big_left_, &big_adv_);
  }
  if (rain_font_) {
    res_free_surface(rain_font_->texture);
    free(rain_font_);
  }
  rain_w_ = rain ? rain->char_width : 0;
  rain_h_ = rain ? rain->char_height : 0;
  rain_font_ = rain.release();
  rain_seen_tick_ = rain_drawn_tick_ = -1, rain_owed_ = 0, rain_pause_until_ = 0;
  if (mid_font_) {
    res_free_surface(mid_font_->texture);
    free(mid_font_);
  }
  mid_font_w_ = mid ? mid->char_width : 0;
  mid_font_h_ = mid ? mid->char_height : 0;
  mid_font_ = mid.release();
  mid_left_.clear(), mid_adv_.clear();
  if (mid_font_) {
    const GRSurface* tex = mid_font_->texture;
    theme::InkSpans(tex->data(), static_cast<int>(tex->row_bytes), mid_font_w_, mid_font_h_, &mid_left_, &mid_adv_);
  }
  if (body_font_) {
    res_free_surface(body_font_->texture);
    free(body_font_);
  }
  body_font_w_ = body ? body->char_width : 0;
  body_font_h_ = body ? body->char_height : 0;
  body_font_ = body.release();
  for (int r = 0; r < 2; ++r) body_left_[r] = body_left[r], body_adv_[r] = body_adv[r];
  if (name_font_) {
    res_free_surface(name_font_->texture);
    free(name_font_);
  }
  name_font_w_ = name ? name->char_width : 0;
  name_font_h_ = name ? name->char_height : 0;
  name_font_ = name.release();
  name_left_.clear(), name_adv_.clear();
  text_left_.clear(), text_adv_.clear();
  if (theme_font_) {  // body text spacing (text_spacing = ink, picker.inc PropT)
    const GRSurface* tex = theme_font_->texture;
    theme::InkSpans(tex->data(), static_cast<int>(tex->row_bytes), theme_font_w_, theme_font_h_, &text_left_, &text_adv_,
                    std::max(3, theme_font_h_ / 12));
  }
  if (name_font_) {
    const GRSurface* tex = name_font_->texture;
    theme::InkSpans(tex->data(), static_cast<int>(tex->row_bytes), name_font_w_, name_font_h_, &name_left_, &name_adv_);
  }
  theme_ = t;
  // Log rows wrap at the theme type's width (never wider than the buffer).
  {
    const int cw = std::max(char_width_, mono_w_);  // rows use the fixed font (DrawLogRow)
    wrap_cols_ = std::min(text_cols_, static_cast<size_t>((ScreenWidth() - 2 * 56) / std::max(1, cw)));
  }
  home_img_ = std::move(home);
  home_sel_img_ = std::move(sel);
  page_img_ = std::move(page);
  title_img_ = std::move(title);
  geo_ = theme::HomeGeometry(theme_);
  steps_.clear();
  console_read_at_ = 0;
  full_pending_ = 2;
  theme_budget_pending_ = !theme_.is_default();
  return true;
}

std::vector<std::pair<std::string, std::string>> ScreenRecoveryUI::ThemeList() {
  std::vector<std::pair<std::string, std::string>> out{ { "default", "Default (Recovery)" } };
  std::vector<std::string> ids;
  for (const char* dir : kThemeDirs) {
    DIR* d = opendir(dir);
    if (!d) continue;
    while (dirent* e = readdir(d)) {
      const std::string id = e->d_name;
      if (id == "default" || !theme::SafeAsset(id) || id[0] == '.') continue;
      if (std::find(ids.begin(), ids.end(), id) == ids.end() && !ThemeDir(id).empty()) ids.push_back(id);
    }
    closedir(d);
  }
  std::sort(ids.begin(), ids.end());
  for (const auto& id : ids) {
    std::string text, name = id;
    theme::Theme t;
    if (ReadSmall(ThemeDir(id) + "/theme.conf", &text) && theme::Parse(text, &t) && !t.name.empty()) name = t.name;
    out.emplace_back(id, name);
  }
  return out;
}

std::string ScreenRecoveryUI::CurrentTheme() {
  std::lock_guard<std::mutex> lg(updateMutex);
  return theme_.id;
}

bool ScreenRecoveryUI::ApplyTheme(const std::string& id, bool persist) {
  std::lock_guard<std::mutex> lg(updateMutex);
  if (!LoadTheme(id)) return false;
  update_screen_locked();  // times the theme; too slow falls back to the default
  if (theme_.id != (id.empty() ? "default" : id)) return false;
  if (persist) {
    // Only onto a mounted /cache: before it is mounted the write would land in rootfs.
    struct stat cache_st, root_st;
    if (stat("/cache", &cache_st) != 0 || stat("/", &root_st) != 0 ||
        cache_st.st_dev == root_st.st_dev) {
      UiAssetError("Cannot save the theme: /cache is not mounted");
    } else {
      if (!choice_store::Ensure() || !custom_settings::WriteDurably(kThemeChoice, theme_.id + "\n"))
        UiAssetError("Cannot save the theme to ", kThemeChoice, ": ", strerror(errno));
    }
  }
  return true;
}

static ScreenRecoveryUI* g_themed_ui = nullptr;

std::vector<std::string> ThemeList() {
  std::vector<std::string> ids;
  if (g_themed_ui)
    for (const auto& t : g_themed_ui->ThemeList()) ids.push_back(t.first);
  return ids;
}
// The choice store is authoritative. "" reloads it (Settings calls that
// at start, right after it mounts /cache); any other id is applied and stored.
// Callers must not hold updateMutex.
bool ApplyTheme(const std::string& name) {
  if (!g_themed_ui) return false;
  std::string id = name;
  if (id == "Default") id = "default";
  if (id.empty()) {
    std::string choice;
    if (ReadSmall(kThemeChoice, &choice)) choice = android::base::Trim(choice);
    for (const auto& candidate : theme::BootThemes(choice)) {
      if (candidate == g_themed_ui->CurrentTheme() || g_themed_ui->ApplyTheme(candidate, false)) return true;
    }
    return false;
  }
  return g_themed_ui->ApplyTheme(id, true);
}
std::string CurrentTheme() { return g_themed_ui ? g_themed_ui->CurrentTheme() : "default"; }
std::string ThemeName(const std::string& id) {
  if (g_themed_ui)
    for (const auto& t : g_themed_ui->ThemeList())
      if (t.first == id) return id == "default" ? "Default" : t.second;
  return id;
}

// Settings -> Theme. Moving the highlight previews the theme at once; the
// previewed row tapped again, or power/enter, keeps it. The top row, back or
// holding power cancels and restores the saved theme.
static Point TouchPosition(const Point& p, int width, int height);

ScreenRecoveryUI::GRSurfaceT* ScreenRecoveryUI::PickerThumb(const std::string& id) {
  auto it = thumbs_.find(id);
  if (it == thumbs_.end()) {
    // Decoded once while the picker is open; a missing or odd file is a
    // placeholder card (picker.inc), never an error page.
    std::unique_ptr<GRSurface> img;
    const std::string dir = id == "default" ? "" : ThemeDir(id);
    if (id == "default") img = LoadBitmap("theme_thumb_default");
    else if (!dir.empty() && access((dir + "/thumb.png").c_str(), R_OK) == 0) img = LoadBitmap(dir + "/thumb.png");
    if (img && (img->width != theme_picker::kThumbW || img->height != theme_picker::kThumbH)) img.reset();
    it = thumbs_.emplace(id, std::move(img)).first;
  }
  return it->second.get();
}

// Settings -> Theme on a styled screen: the gallery (theme_picker.h). A tap
// or power previews a theme full screen; Apply (power) keeps it, Cancel
// (hold power) restores the saved theme and goes back to the gallery; back
// from the gallery leaves with the saved theme.
void ScreenRecoveryUI::ShowThemePicker() {
  if (!Styled()) return ShowThemeList();
  const auto list = ThemeList();
  const std::string original = CurrentTheme();
  theme_picker::State s = theme_picker::Make(list, original, theme_picker::ViewBottom(kActivityTop - char_height_ - 16));
  // Every thumbnail decoded before the first frame: no frame pays for a PNG.
  for (const auto& e : s.themes) PickerThumb(e.id);
  {
    std::lock_guard<std::mutex> lg(updateMutex);
    page_hold_.Release();
    picker_home_ = CreateMenu(std::vector<std::string>{},
                              { "Install", "Wipe", "Backup", "Restore", "Mount", "Files", "Advanced", "Reboot",
                                "Activity logs" },
                              0);
    picker_fling_v_ = picker_fling_px_ = 0;
    picker_ = &s;
    update_screen_locked();
  }
  FlushKeys();
  for (bool done = false; !done;) {
    const InputEvent evt = WaitInputEvent();
    theme_picker::Action a;
    if (evt.type() == EventType::EXTRA) {
      if (evt.key() != static_cast<int>(KeyError::INTERRUPTED)) continue;
      a.kind = theme_picker::Action::Leave;
    } else if (evt.type() == EventType::TOUCH) {
      const auto p = TouchPosition(evt.pos(), ScreenWidth(), ScreenHeight());
      const bool back = p.x() >= kBackX && p.x() <= kBackX + kBackSize && p.y() >= kBackY && p.y() <= kBackY + kBackSize;
      std::lock_guard<std::mutex> lg(updateMutex);
      picker_fling_v_ = 0;
      a = theme_picker::OnTap(s, p.x(), p.y(), back);
    } else {
      std::lock_guard<std::mutex> lg(updateMutex);
      a = theme_picker::OnKey(s, evt.key());
    }
    using K = theme_picker::Action;
    switch (a.kind) {
      case K::Redraw: {
        std::lock_guard<std::mutex> lg(updateMutex);
        update_screen_locked();
        break;
      }
      case K::Preview:
        if (!ApplyTheme(s.themes[a.index].id, false)) {
          Print("Theme %s failed to load\n", s.themes[a.index].name.c_str());
          {
            std::lock_guard<std::mutex> lg(updateMutex);
            s.mode = theme_picker::Mode::Grid;
          }
          ApplyTheme(original, false);
        }
        break;
      case K::Restore: ApplyTheme(original, false); break;
      case K::Apply:
        if (!ApplyTheme(s.themes[a.index].id, true)) ApplyTheme(original, false);
        done = true;
        break;
      case K::Leave: ApplyTheme(original, false); done = true; break;
      case K::None: break;
    }
  }
  std::lock_guard<std::mutex> lg(updateMutex);
  picker_ = nullptr;
  picker_fling_v_ = 0;
  picker_home_.reset();
  thumbs_.clear();  // ~1 MiB each: freed when the picker closes
  update_screen_locked();
}

// The stock (unstyled) screen: the text list with live preview.
void ScreenRecoveryUI::ShowThemeList() {
  const auto list = ThemeList();
  const std::string original = CurrentTheme();
  const auto rows = theme_picker::Rows(list, original);
  size_t previewed = theme_picker::SavedRow(list, original);
  {
    std::lock_guard<std::mutex> lg(updateMutex);
    page_hold_.Release();
    menu_ = CreateMenu({ "Theme", "Highlight a theme to preview it.", "Tap it again or press power to keep." },
                       rows, previewed);
    update_screen_locked();
  }
  FlushKeys();
  for (;;) {
    const InputEvent evt = WaitInputEvent();
    int pick = -1;
    bool keep = false, cancel = false;
    if (evt.type() == EventType::EXTRA) {
      if (evt.key() == static_cast<int>(KeyError::INTERRUPTED)) cancel = true;
      else continue;
    } else if (evt.type() == EventType::TOUCH) {
      const int r = SelectMenu(evt.pos());
      if (r == Device::kGoBack || r == 0) cancel = true;
      else if (r > 0) {
        keep = static_cast<size_t>(r) == previewed;
        pick = r;
      }
    } else {
      const int key = evt.key();
      if (key == KEY_UP || key == KEY_VOLUMEUP) pick = SelectMenu(static_cast<int>(previewed) - 1);
      else if (key == KEY_DOWN || key == KEY_VOLUMEDOWN) pick = SelectMenu(static_cast<int>(previewed) + 1);
      else if (key == KEY_SCROLLUP || key == KEY_PAGEUP) ScrollMenu(-1);  // a drag: move the view only
      else if (key == KEY_SCROLLDOWN || key == KEY_PAGEDOWN) ScrollMenu(1);
      else if (key == KEY_POWER || key == KEY_ENTER) keep = true;
      else if (key == KEY_BACK || key == KEY_BACKSPACE || key == KEY_ESC) cancel = true;
    }
    if (pick >= 0 && static_cast<size_t>(pick) < rows.size() && static_cast<size_t>(pick) != previewed) {
      // Row 0 (Cancel) previews the saved theme again.
      const std::string id = pick == 0 ? original : list[pick - 1].first;
      if (ApplyTheme(id, false)) previewed = pick;
      else Print("Theme %s failed to load\n", id.c_str());
    }
    if (keep && previewed == 0) cancel = true, keep = false;
    if (keep) {
      ApplyTheme(list[previewed - 1].first, true);
      break;
    }
    if (cancel) {
      ApplyTheme(original, false);
      break;
    }
  }
  std::lock_guard<std::mutex> lg(updateMutex);
  // Back to the page that opened the picker: keep the picker on screen until
  // that page is drawn complete (no frame of the bare log page in between).
  if (Styled()) page_hold_.Leave(&menu_);
  else menu_.reset();
  update_screen_locked();
}

// Redraws everything on the screen. Does not flip pages. Should only be called with updateMutex
// locked.
void ScreenRecoveryUI::draw_screen_locked() {
  if (theme_budget_pending_) {
    // The first full redraw of a newly loaded theme is timed; a theme too slow
    // for this phone falls back to the default (boot, picker and settings alike).
    theme_budget_pending_ = false;
    const double t0 = now();
    draw_screen_locked();
    const double ms = (now() - t0) * 1000;
    if (ms > kThemeBudgetMs) {
      UiAssetError("Theme ", theme_.id, " took ", ms, " ms per frame; using the default");
      LoadTheme("default");
      draw_screen_locked();
    }
    return;
  }
  // Between two pages the one just left is drawn, never the bare log page.
  page_hold::PageHold<Menu>::Draw hold(page_hold_, &menu_);
  // Rain: a full frame over the 8 ms budget while a job runs (install IO
  // competing for the CPU) holds the rain still for 3 s; live frames resume.
  struct RainPace {
    ScreenRecoveryUI* ui;
    double t0 = now();
    ~RainPace() {
      if (ui->RainOn() && ui->activity_.state == 1 && now() - t0 > 0.008) ui->rain_pause_until_ = now() + 3;
    }
  } rain_pace{ this };
  // Other pages also change the live panel geometry. Rebuild it on return.
  if (!console_open_ || cred_open_ || picker_) console_bg_key_.clear();
  // Styled pages never draw the progress hero for an install: the LOG page with
  // the installer text, on every path (install_console.h).
  if (install_console::Shown(show_text, console_open_, Styled()) == install_console::View::kHero) {
    draw_background_locked();
    page_name_ = "Install";
    if (Styled()) DrawPageHeader(false, false);
    draw_foreground_locked();
    return;
  }

  if (cred_open_ && Styled()) {
    gr_color(0, 0, 0, 255);
    gr_clear();
    DrawCredential();
    return;
  }
  if (picker_ && Styled()) {
    gr_color(0, 0, 0, 255);
    gr_clear();
    pagesIdentical = false;
    DrawThemePicker();
    return;
  }
  if (console_open_ && Styled()) {
    // Reuse static ink during scroll, then refresh live layers and text.
    // Its title is Console, whatever page was up before (the install's
    // confirmation, the LOG page): set before the background key is taken.
    page_name_ = "Console";
    // Both buffers carry the cached background once two frames came from it:
    // then only the console card rows need it again.
    const std::string key = ConsoleBackgroundKey();
    const bool same_bg = key == console_bg_key_ && console_bg_;
    console_bg_uses_ = same_bg ? console_bg_uses_ + 1 : 0;
    const bool restored = same_bg && (console_bg_uses_ > 2 && !RainOn() ? gr_restore_rows(console_bg_.get(), kConsoleTop, kConsoleBottom)
                                                         : gr_restore_frame(console_bg_.get()));
    if (!restored) {
      console_bg_uses_ = 0;
      gr_color(0, 0, 0, 255);
      gr_clear();
      DrawBackdrop();
      DrawPageHeader(true, false);
      DrawConsoleCard();
      DrawSampledActivity();
      gr_save_frame(&console_bg_);
      console_bg_key_ = key;
    } else {
      RefreshConsoleLive();
    }
    DrawConsole();
    return;
  }
  gr_color(0, 0, 0, 255);
  gr_clear();

  if (HasDashboard()) {
    DrawDashboard();
    return;
  }
  draw_menu_and_text_buffer_locked(GetMenuHelpMessage());
  if (tiles_ && !fastbootd_logo_enabled_) DrawActivity();
  if (!Styled()) draw_battery_capacity_locked();
}

// Draws the menu and text buffer on the screen. Should only be called with updateMutex locked.
void ScreenRecoveryUI::draw_menu_and_text_buffer_locked(
    const std::vector<std::string>& help_message) {
  const int bottom = tiles_ && !fastbootd_logo_enabled_ ? kActivityTop : ScreenHeight();
  int y = margin_height_;

  if (Styled()) {
    // Sub page name and items for the themed header and row markers.
    page_name_.clear();
    page_items_.clear();
    if (!menu_) page_name_ = "Log";  // text page: the install log or an error
    if (menu_ && !menu_->IsMain()) {
      page_name_ = PageNameOf(menu_->TextHeaders());
      for (size_t i = 0; i < menu_->ItemsCount(); ++i) page_items_.push_back(menu_->TextItem(i));
    }
    DrawBackdrop();
    DrawPageHeader(menu_ && !menu_->IsMain(), menu_ && menu_->selection() == -1);
    y = kPageTop;
  } else if (menu_) {
    auto& logo = fastbootd_logo_enabled_ ? fastbootd_logo_ : lineage_logo_;
    auto logo_width = gr_get_width(logo.get());
    auto logo_height = gr_get_height(logo.get());
    auto centered_x = ScreenWidth() / 2 - logo_width / 2;
    DrawSurface(logo.get(), 0, 0, logo_width, logo_height, centered_x, y);
    y += logo_height;

    if (!menu_->IsMain()) {
      auto icon_w = gr_get_width(back_icon_.get());
      auto icon_h = gr_get_height(back_icon_.get());
      auto icon_x = (centered_x - margin_width_) / 2 - icon_w / 2 + margin_width_;
      auto icon_y = y - logo_height / 2 - icon_h / 2;
      gr_blit(back_icon_sel_ && menu_->selection() == -1 ? back_icon_sel_.get() : back_icon_.get(),
              0, 0, icon_w, icon_h, icon_x, icon_y);
    }
  }

  // Key-only users get one hint line above the Activity panel (key_nav.h).
  const bool key_hint = menu_ && key_nav::ShowKeyHint(Styled(), menu_->IsMain());
  // Styled pages: the build lines (version, product) are a quiet footer on
  // Advanced only, never red text under the header.
  // Parts that do not fit one line go on the next (theme::FooterLines): never cut.
  std::vector<std::string> footer;
  const int foot_x = margin_width_ + kMenuIndent;
  if (Styled() && menu_ && page_name_ == "Advanced")
    footer = theme::FooterLines(title_lines_, ScreenWidth() - 2 * foot_x, [&](const std::string& s) {
      return body_font_w_ ? BW(s) : static_cast<int>(s.size()) * char_width_;
    });
  const int foot_pitch = (body_font_w_ ? TCH() : char_height_) + 8;
  const int foot_h = footer.empty() ? 0 : static_cast<int>(footer.size()) * foot_pitch + 8;
  const int menu_bottom = (key_hint ? bottom - char_height_ - 24 : bottom) - foot_h;
  if (menu_) {
    int x = margin_width_ + kMenuIndent;
    if (!title_lines_.empty() && !Styled()) {
      SetColor(UIElement::INFO);
      y += DrawTextLines(x, y, title_lines_);
    }
    if (Styled() && !menu_->TextHeaders().empty())
      y += DrawPageHeadings(x, y, menu_->TextHeaders());
    else
      y += menu_->DrawHeader(x, y);
    menu_start_y_ = y + 12; // Skip horizontal rule and some margin
    menu_->SetMenuHeight(std::max(MenuItemHeight(), menu_bottom - menu_start_y_));
    y += menu_->DrawItems(x, y, ScreenWidth(), IsLongPress());
    if (key_hint) {
      SetColor(UIElement::INFO);
      // Light themes too: the hint takes the theme's mute, lifted to 4.5:1.
      if (!theme_.is_default()) Col(theme::Readable(theme_.mute, theme_.bg));
      // In the theme's proportional body type when it has one.
      if (body_font_w_) BText(x, menu_bottom + foot_h + 8, ui_strings::kKeyHint, false);
      else DrawTextLine(x, menu_bottom + foot_h + 8, ui_strings::kKeyHint, false);
    }
    if (!footer.empty()) {
      SetColor(UIElement::INFO);
      Col(theme::Readable(theme_.is_default() ? theme::Rgb{ 150, 140, 138 } : theme_.mute, theme_.bg));
      for (size_t i = 0; i < footer.size(); ++i) {
        const int fy = menu_bottom + 8 + static_cast<int>(i) * foot_pitch;
        if (body_font_w_) BText(x, fy, footer[i], false);
        else DrawTextLine(x, fy, footer[i], false);
      }
    }
    if (key_hint) {
    } else if (!help_message.empty()) {
      y -= MenuItemSpacing();
      y += 12; // Skip horizontal rule and some margin
      SetColor(UIElement::INFO);
      y += DrawTextLines(x, y, help_message);
    }
  }

  // Display from the bottom up, until we hit the top of the screen, the bottom of the menu, or
  // we've displayed the entire text buffer.
  // Styled menus carry no log lines: every Print would change the page under
  // the user's finger. The Activity panel shows the newest line, the console all.
  if (Styled() && menu_ && tiles_ && !fastbootd_logo_enabled_) return;
  SetColor(UIElement::LOG);
  int row = text_row_;
  size_t count = 0;
  if (Styled() && !menu_) {
    // Text page (install log, error): a card sized to the log, read from the
    // top, newest line last; older lines drop off the top when it is full.
    // Tight rows, one half-row gap per run of blank lines, art blocks whole
    // (log_layout.h).
    std::vector<std::string> all;
    for (int r = text_row_; count < text_rows_; ++count) {
      all.push_back(text_[r]);
      if (--r < 0) r = text_rows_ - 1;
    }
    while (!all.empty() && all.back().empty()) all.pop_back();  // unused rows above the log
    const int pitch = LogPitch();
    const auto rows = log_layout::Fit(all, pitch, std::max(pitch, bottom - 8 - y - 48));
    if (rows.empty()) return;
    int h = 48;
    for (const auto& r : rows) h += r.h;
    DrawLogPanel(24, y - 16, ScreenWidth() - 48, h);
    SetColor(UIElement::LOG);
    int ty = y + 8;
    for (const auto& r : rows) {
      if (!r.text.empty()) DrawLogRow(56, ty, r.text);
      ty += r.h;
    }
    return;
  }
  // Styled pages: the log sits inside the card, clear of its edges.
  const int log_x = Styled() ? std::max(margin_width_, 56) : margin_width_;
  const int log_bottom = Styled() && !menu_ ? bottom - 48 : menu_bottom - margin_height_;
  const int pitch = Styled() ? LogPitch() : char_height_;
  for (int ty = log_bottom - pitch; ty >= y && count < text_rows_;
       ty -= pitch, ++count) {
    if (Styled()) DrawLogRow(log_x, ty, text_[row]);
    else DrawMonoLine(log_x, ty, text_[row], false);
    --row;
    if (row < 0) row = text_rows_ - 1;
  }
}

// Draws the battery capacity on the screen. Should only be called with updateMutex locked.
void ScreenRecoveryUI::draw_battery_capacity_locked() {
  int x;
  int y = margin_height_ + gr_get_height(lineage_logo_.get());
  int icon_x, icon_y, icon_h, icon_w;

  if (is_battery_less) return;

  // Battery status
  std::string batt_capacity = std::to_string(batt_capacity_) + '%';

  if (charging_)
    batt_capacity.push_back('+');
  else if (batt_capacity.back() == '+')
    batt_capacity.pop_back();

  if (menu_) {
    // Battery icon
    x = (ScreenWidth() - margin_width_ * 2 - kMenuIndent) - char_width_;

    SetColor(UIElement::INFO);

    // Top
    icon_x = x + char_width_ / 3;
    icon_y = y;
    icon_w = char_width_ / 3;
    icon_h = char_height_ / 12;
    gr_fill(icon_x, icon_y, icon_x + icon_w, icon_y + icon_h);

    // Main rect
    icon_x = x;
    icon_y = y + icon_h;
    icon_w = char_width_;
    icon_h = char_height_ - (char_height_ / 12);
    gr_fill(icon_x, icon_y, icon_x + icon_w, icon_y + icon_h);

    // Capacity
    if (batt_capacity_ <= 15) SetColor(UIElement::BATTERY_LOW);
    icon_x = x + char_width_ / 6;
    icon_y = y + char_height_ / 12;
    icon_w = char_width_ - (2 * char_width_ / 6);
    icon_h = char_height_ - (3 * char_height_ / 12);
    int cap_h = icon_h * batt_capacity_ / 100;
    gr_fill(icon_x, icon_y + icon_h - cap_h, icon_x + icon_w, icon_y + icon_h);
    gr_color(0, 0, 0, 255);
    gr_fill(icon_x, icon_y, icon_x + icon_w, icon_y + icon_h - cap_h);

    x -= char_width_;  // Separator

    // Battery text
    SetColor(UIElement::INFO);
    x -= batt_capacity.size() * char_width_;
    DrawTextLine(x, icon_y, batt_capacity.c_str(), false);
  }
}

// Redraw everything on the screen and flip the screen (make it visible).
// Should only be called with updateMutex locked.
void ScreenRecoveryUI::update_screen_locked() {
  if (locale_preview_) return;
  draw_screen_locked();
  TimedFlip();
  full_pending_ = 1;  // the other buffer still shows an older frame
}

// Updates only the progress bar, if possible, otherwise redraws the screen.
// Should only be called with updateMutex locked.
// The installer's raw percent over its scopes (it falls when a new scope
// opens): the operation shows it only rising (operation.h).
void ScreenRecoveryUI::FeedOperationProgress() {
  if (progressBarType == DETERMINATE)
    op_.Progress(static_cast<int>((progressScopeStart + progress * progressScopeSize) * 100));
}

void ScreenRecoveryUI::update_progress_locked() {
  if (locale_preview_) return;
  FeedOperationProgress();
  // Styled pages carry the Activity panel, which must follow the progress too,
  // but only a change in the shown percent is worth a full redraw.
  if (Styled() && (show_text || max_stage == -1)) {
    const int percent =
        progressBarType == DETERMINATE
            ? std::clamp(static_cast<int>((progressScopeStart + progress * progressScopeSize) * 100), 0, 100)
            : -1;
    if (percent == drawn_percent_ && progressBarType == drawn_progress_type_ && pagesIdentical) return;
    drawn_percent_ = percent;
    drawn_progress_type_ = progressBarType;
    update_screen_locked();
    pagesIdentical = true;
    return;
  }
  if (show_text || !pagesIdentical || Styled()) {
    draw_screen_locked();  // Must redraw the whole screen
    pagesIdentical = true;
  } else {
    draw_foreground_locked();  // Draw only the progress bar and overlays
  }
  TimedFlip();
}

void ScreenRecoveryUI::BattMonitorThreadLoop() {
  using aidl::android::hardware::health::BatteryStatus;
  using android::hardware::health::InitHealthdConfig;

  auto config = std::make_unique<healthd_config>();
  InitHealthdConfig(config.get());

  auto batt_monitor = std::make_unique<android::BatteryMonitor>();
  batt_monitor->init(config.get());

  bool is_first_call = true;

  while (!batt_monitor_thread_stopped_) {
    // Read the battery without updateMutex (the first read may retry for up to
    // 5 s at boot, which froze every other screen writer); draw under it.
    auto charge_status = static_cast<BatteryStatus>(batt_monitor->getChargeStatus());
    // Treat unknown status as on charger.
    bool charging = (charge_status != BatteryStatus::DISCHARGING &&
                     charge_status != BatteryStatus::NOT_CHARGING &&
                     charge_status != BatteryStatus::FULL);
    android::BatteryProperty prop;
    android::base::Timer t;
    android::status_t status;
    while (t.duration() < 5s) {
      status = batt_monitor->getProperty(android::BATTERY_PROP_CAPACITY, &prop);
      if (status == android::OK || !is_first_call) {
        break;
      }
      LOG(WARNING) << "Trying again for reinitializing battery info";
      batt_monitor->init(config.get());
      std::this_thread::sleep_for(100ms);
    }
    is_first_call = false;
    // If we can't read battery percentage, it may be a device without battery. In this
    // situation, use 100 as a fake battery percentage.
    if (status != android::OK) {
      prop.valueInt64 = 100;
    }
    {
      std::lock_guard<std::mutex> lg(updateMutex);
      bool redraw = false;
      if (charging_ != charging) {
        charging_ = charging;
        redraw = true;
      }
      int32_t batt_capacity = static_cast<int32_t>(prop.valueInt64);
      if (batt_capacity_ != batt_capacity) {
        batt_capacity_ = batt_capacity;
        redraw = true;
      }
      if (redraw) update_screen_locked();
    }
    std::this_thread::sleep_for(5s);
  }
}

void ScreenRecoveryUI::ProgressThreadLoop() {
  double next_poll = 0;
  long stock_minute = 0;
  while (!progress_thread_stopped_) {
    double interval;
    double start = now();
    bool redraw = false;
    {
      std::unique_lock<std::mutex> lg(updateMutex);
      if (locale_preview_) {
        lg.unlock();
        usleep(20000);
        continue;
      }
      interval = FishOn() || activity_.state == 1 ? 1.0 / 24 : 1.0 / animation_fps_;
      // Partial frames (fish, Activity) see the same page as the full frame.
      page_hold::PageHold<Menu>::Draw hold(page_hold_, &menu_);
      const bool timing = fling_v_ != 0 || menu_fling_v_ != 0 || picker_fling_v_ != 0 || drag_dirty_;
      const double flip_before = g_fs.flip;

      // Styled pages: full redraws only on change (input, progress, polled
      // state); in between only the fish and the live Activity parts move.
      StepFling(start);
      const bool animated = Styled() && (show_text || max_stage == -1);
      if (motion_frame_) {
        motion_frame_ = false;
        last_motion_t_ = start;
        const double want = console_px_;
        if (animated) {
          draw_screen_locked();
          TimedFlip();
          full_pending_ = 1;  // the other buffer still shows the previous position
        } else {
          update_screen_locked();
        }
        if (console_open_ && console_px_ != want) fling_v_ = 0;  // DrawConsole clamped at an end
      } else if (animated) {
        const bool install_page = install_console::Shown(show_text, console_open_, Styled()) == install_console::View::kHero;
        if (full_pending_ > 0) {
          DrawOwedFrame([this] { draw_screen_locked(); });
          TimedFlip();
        } else if (!DrawAnimationFrame(install_page)) {
          update_screen_locked();
        } else if (anim_drew_) {
          TimedFlip();
        }
      }
      if (!animated && show_text && tiles_ && !fastbootd_logo_enabled_ && start >= next_poll) {
        // The stock page with the Activity tile: redraw only when what it shows
        // changed, not every half second (each flip is a frame that can flash).
        next_poll = start + 0.5;
        const long minute = ClockStamp();
        if (ActivityChanged(ComputeActivity()) || minute != stock_minute) redraw = true;
        stock_minute = minute;
      }
      // update the installation animation, if active
      // skip this if we have a text overlay (too expensive to update)
      if ((current_icon_ == INSTALLING_UPDATE || current_icon_ == ERASING) && !show_text && !animated) {
        if (!intro_done_) {
          if (current_frame_ == intro_frames_.size() - 1) {
            intro_done_ = true;
            current_frame_ = 0;
          } else {
            ++current_frame_;
          }
        } else {
          current_frame_ = (current_frame_ + 1) % loop_frames_.size();
        }

        redraw = true;
      }

      // move the progress bar forward on timed intervals, if configured
      int duration = progressScopeDuration;
      if (progressBarType == DETERMINATE && duration > 0) {
        double elapsed = now() - progressScopeTime;
        float p = 1.0 * elapsed / duration;
        if (p > 1.0) p = 1.0;
        if (p > progress) {
          progress = p;
          if (animated) update_progress_locked();
          else redraw = true;
        }
      }

      if (redraw) update_progress_locked();
      // A screenshot request on a page that is not redrawing: one full frame.
      if (shot_poll_.Due(start, [] { return access(shot_request::kRequest, F_OK) == 0 || lab_ui::Pending(); })) update_screen_locked();
      if (timing) ReportFrame(now() - start - (g_fs.flip - flip_before));
      else FlushFrames();
    }

    double end = now();
    // minimum of 20ms delay between frames
    double delay = interval - (end - start);
    bool moving;
    {
      // Follow a finger or a fling at 60 fps; otherwise the usual frame rate.
      std::lock_guard<std::mutex> lg(updateMutex);
      // A finger still on the glass sends the next move within a frame or two:
      // keep the fast cadence until it has been still for a quarter second.
      moving = fling_v_ != 0 || menu_fling_v_ != 0 || picker_fling_v_ != 0 || drag_dirty_ || end - last_motion_t_ < 0.25;
    }
    if (moving) delay = 1.0 / 60 - (end - start);
    if (delay < 0.001) delay = 0.001;
    else if (delay < 0.02 && !moving) delay = 0.02;
    usleep(static_cast<useconds_t>(delay * 1000000));
  }
}

std::unique_ptr<GRSurface> ScreenRecoveryUI::LoadBitmap(const std::string& filename) {
  GRSurface* surface;
  if (auto result = res_create_display_surface(filename.c_str(), &surface); result < 0) {
    UiAssetError("Failed to load bitmap ", filename, " (error ", result, ")");
    return nullptr;
  }
  return std::unique_ptr<GRSurface>(surface);
}

std::unique_ptr<GRSurface> ScreenRecoveryUI::LoadLocalizedBitmap(const std::string& filename) {
  GRSurface* surface;
  auto result = res_create_localized_alpha_surface(filename.c_str(), locale_.c_str(), &surface);
  if (result == 0) {
    return std::unique_ptr<GRSurface>(surface);
  }

  result = res_create_localized_alpha_surface(filename.c_str(), DEFAULT_LOCALE, &surface);
  if (result == 0) {
    return std::unique_ptr<GRSurface>(surface);
  }

  return nullptr;
}

static char** Alloc2d(size_t rows, size_t cols) {
  char** result = new char*[rows];
  for (size_t i = 0; i < rows; ++i) {
    result[i] = new char[cols];
    memset(result[i], 0, cols);
  }
  return result;
}

// Choose the right background string to display during update.
void ScreenRecoveryUI::SetSystemUpdateText(bool security_update) {
  if (security_update) {
    installing_text_ = LoadLocalizedBitmap("installing_security_text");
  } else {
    installing_text_ = LoadLocalizedBitmap("installing_text");
  }
  Redraw();
}

bool ScreenRecoveryUI::InitTextParams() {
  // gr_init() would return successfully on font initialization failure.
  if (gr_sys_font() == nullptr) {
    return false;
  }
  gr_font_size(gr_sys_font(), &char_width_, &char_height_);
  gr_font_size(gr_menu_font(), &menu_char_width_, &menu_char_height_);
  gr_font_size(gr_sys_font(), &mono_w_, &mono_h_);
  text_rows_ = (ScreenHeight() - margin_height_ * 2) / char_height_;
  // Styled pages draw the log inside a card at x 56, so wrap to that width.
  text_cols_ = (ScreenWidth() - std::max(margin_width_, 56) * 2) / char_width_;
  return true;
}

bool ScreenRecoveryUI::LoadWipeDataMenuText() {
  // Ignores the errors since the member variables will stay as nullptr.
  cancel_wipe_data_text_ = LoadLocalizedBitmap("cancel_wipe_data_text");
  factory_data_reset_text_ = LoadLocalizedBitmap("factory_data_reset_text");
  try_again_text_ = LoadLocalizedBitmap("try_again_text");
  wipe_data_confirmation_text_ = LoadLocalizedBitmap("wipe_data_confirmation_text");
  wipe_data_menu_header_text_ = LoadLocalizedBitmap("wipe_data_menu_header_text");
  return true;
}

static bool InitGraphics() {
  // Default timeout is 5 seconds, same as init wait for file
  // 10ms increments
  const unsigned timeout =
      android::base::GetIntProperty("ro.recovery.ui.graphics_timeout_ms", 5000) / 10;
  for (auto retry = timeout; retry > 0; --retry) {
    if (gr_init() == 0) {
      if (retry < timeout) {
        // Log message like init wait for file completion log for consistency.
        LOG(WARNING) << "wait for 'graphics' took " << ((timeout - retry) * 10) << "ms";
      }
      return true;
    }
    std::this_thread::sleep_for(10ms);
  }
  // Log message like init wait for file timeout log for consistency.
  LOG(ERROR) << "timeout wait for 'graphics' took " << (timeout * 10) << "ms";
  return false;
}

bool ScreenRecoveryUI::Init(const std::string& locale) {
  RecoveryUI::Init(locale);

  if (!InitGraphics()) {
    return false;
  }
  is_graphics_available = true;

  if (!InitTextParams()) {
    return false;
  }
  menu_draw_funcs_ = std::make_unique<MenuDrawFunctions>(*this);

  if (blank_unblank_on_init_) {
    gr_fb_blank(true);
    gr_fb_blank(false);
  }

  // Are we portrait or landscape?
  layout_ = (gr_fb_width() > gr_fb_height()) ? LANDSCAPE : PORTRAIT;
  // Are we the large variant of our base layout?
  if (gr_fb_height() > PixelsFromDp(800)) ++layout_;

  text_ = Alloc2d(text_rows_, text_cols_ + 1);
  file_viewer_text_ = Alloc2d(text_rows_, text_cols_ + 1);

  text_col_ = text_row_ = 0;

  // Set up the locale info.
  SetLocale(locale);

  if (ScreenWidth() == 1080 && ScreenHeight() == 2400) {
    // gr_blit checks destination bounds only. Reject the entire dashboard
    // if any sprite sheet is missing or has incompatible frame dimensions.
    auto sprite = [this](const char* name, size_t width, size_t height) {
      auto image = LoadBitmap(name);
      if (image && (image->width != width || image->height != height)) {
        LOG(ERROR) << "Unexpected sprite dimensions for " << name;
        image.reset();
      }
      return image;
    };
    title_ = sprite("custom_title", 1080, 250);
    fish_ = sprite("custom_fish", 256, 128 * 29);
    if (title_ && fish_) tiles_ = sprite("custom_tiles", 474, 360 * 8);
    g_themed_ui = this;
    // The theme chosen in Advanced -> Theme; the default when it cannot load.
    // The default theme loads too: its display type (sub page headlines) comes
    // from LoadTheme("default"); skipped, every sub page showed the title sprite.
    std::string choice;
    if (tiles_) {
      if (ReadSmall(kThemeChoice, &choice)) choice = android::base::Trim(choice);
      for (const auto& id : theme::BootThemes(choice))
        if (LoadTheme(id)) break;
    }
  }
  error_icon_ = LoadBitmap("icon_error");

  progress_bar_empty_ = LoadBitmap("progress_empty");
  progress_bar_fill_ = LoadBitmap("progress_fill");
  stage_marker_empty_ = LoadBitmap("stage_empty");
  stage_marker_fill_ = LoadBitmap("stage_fill");

  erasing_text_ = LoadLocalizedBitmap("erasing_text");
  no_command_text_ = LoadLocalizedBitmap("no_command_text");
  error_text_ = LoadLocalizedBitmap("error_text");

  back_icon_ = LoadBitmap("ic_back");
  back_icon_sel_ = LoadBitmap("ic_back_sel");
  if (android::base::GetBoolProperty("ro.boot.dynamic_partitions", false) ||
      android::base::GetBoolProperty("ro.fastbootd.available", true)) {
    lineage_logo_ = LoadBitmap("logo_image_switch");
    fastbootd_logo_ = LoadBitmap("fastbootd");
  } else {
    lineage_logo_ = LoadBitmap("logo_image");
  }

  // Background text for "installing_update" could be "installing update" or
  // "installing security update". It will be set after Init() according to the commands in BCB.
  installing_text_.reset();

  LoadWipeDataMenuText();

  LoadAnimation();

  is_battery_less = android::base::GetBoolProperty("ro.recovery.batteryless", false);
  if (!is_battery_less)
    // Keep the battery capacity updated.
    batt_monitor_thread_ = std::thread(&ScreenRecoveryUI::BattMonitorThreadLoop, this);

  // Keep the progress bar updated, even when the process is otherwise busy.
  progress_thread_ = std::thread(&ScreenRecoveryUI::ProgressThreadLoop, this);

  // set the callback for hall sensor event
  (void)ev_sync_sw_state([this](auto&& a, auto&& b) { return this->SetSwCallback(a, b);});

  return true;
}

std::string ScreenRecoveryUI::GetLocale() const {
  return locale_;
}

void ScreenRecoveryUI::LoadAnimation() {
  std::unique_ptr<DIR, decltype(&closedir)> dir(opendir(Paths::Get().resource_dir().c_str()),
                                                closedir);
  dirent* de;
  std::vector<std::string> intro_frame_names;
  std::vector<std::string> loop_frame_names;

  while ((de = readdir(dir.get())) != nullptr) {
    int value, num_chars;
    if (sscanf(de->d_name, "intro%d%n.png", &value, &num_chars) == 1) {
      intro_frame_names.emplace_back(de->d_name, num_chars);
    } else if (sscanf(de->d_name, "loop%d%n.png", &value, &num_chars) == 1) {
      loop_frame_names.emplace_back(de->d_name, num_chars);
    }
  }

  size_t intro_frames = intro_frame_names.size();
  size_t loop_frames = loop_frame_names.size();

  // It's okay to not have an intro.
  if (intro_frames == 0) intro_done_ = true;
  // But you must have an animation.
  if (loop_frames == 0) abort();

  std::sort(intro_frame_names.begin(), intro_frame_names.end());
  std::sort(loop_frame_names.begin(), loop_frame_names.end());

  intro_frames_.clear();
  intro_frames_.reserve(intro_frames);
  for (const auto& frame_name : intro_frame_names) {
    intro_frames_.emplace_back(LoadBitmap(frame_name));
  }

  loop_frames_.clear();
  loop_frames_.reserve(loop_frames);
  for (const auto& frame_name : loop_frame_names) {
    loop_frames_.emplace_back(LoadBitmap(frame_name));
  }
}

void ScreenRecoveryUI::SetBackground(Icon icon) {
  std::lock_guard<std::mutex> lg(updateMutex);
  if (icon == INSTALLING_UPDATE || icon == ERASING) page_hold_.Release();  // an operation starts

  current_icon_ = icon;
  if (icon == INSTALLING_UPDATE) first_error_.clear();  // a new install starts

  update_screen_locked();
}

void ScreenRecoveryUI::SideloadWaiting(bool waiting) {
  std::lock_guard<std::mutex> lg(updateMutex);
  if (op_.phase() == operation::Phase::kRunning) return;
  pending_sideload_ = waiting;
  if (waiting) {
    // Without a menu the text renderer displays the full recovery log.
    // Replace a held install result only when its waiting page is ready.
    if (show_text && install_console_) return;
    EnterSideloadWaitingLocked();
  } else {
    arbiter_.Retire(custom::PanelArbiter::kSideload);
  }
  update_screen_locked();
}

void ScreenRecoveryUI::EnterSideloadWaitingLocked() {
  if (!pending_sideload_) return;
  pending_sideload_ = false;
  op_ = {};
  if (current_icon_ == ERROR) current_icon_ = NONE;
  first_error_.clear();
  arbiter_.RetireError();
  arbiter_.Retire(custom::PanelArbiter::kTask);
}

void ScreenRecoveryUI::BeginOperation(OperationKind kind, const std::string& name) {
  std::lock_guard<std::mutex> lg(updateMutex);
  const bool install = kind == OperationKind::kInstall;
  const auto k = install ? operation::Kind::kInstall
                 : kind == OperationKind::kWipe ? operation::Kind::kWipe : operation::Kind::kTask;
  if (!op_.Begin(k, name, now())) {
    LOG(WARNING) << "Operation " << name << " begins while another runs: ignored";
    return;
  }
  pending_sideload_ = false;
  // Retire the last operation's failure before the very first redraw.
  if (current_icon_ == ERROR) current_icon_ = NONE;
  first_error_.clear();
  arbiter_.RetireError();
  // A new install owns a new, empty output buffer (the install console's text).
  if (install) {
    last_step_.clear();
    command_preview_ = false;  // the real install now owns the console through reboot
    installer_out_.clear();
    ++installer_gen_;
  }
  // An install opens the live console (install_console.h), unless a console is up already.
  if (install && Styled() && tiles_ && !fastbootd_logo_enabled_ && (!console_open_ || install_console_ || SideloadWakePending())) {
    console_bg_uses_ = 0;
    console_scroll_ = 0;
    console_px_ = 0;
    fling_v_ = 0;
    console_lines_.clear();
    console_size_ = -1;
    console_read_at_ = 0;
    console_log_ = "/tmp/recovery.log";
    console_title_ = "CONSOLE";
    console_open_ = install_console_ = true;
  }
  update_screen_locked();
}

void ScreenRecoveryUI::EndOperation(bool ok, const std::string& detail) {
  std::lock_guard<std::mutex> lg(updateMutex);
  if (!op_.End(ok, detail, now())) return;  // nothing ran (it ended before it began)
  update_screen_locked();
}

void ScreenRecoveryUI::SetProgressType(ProgressType type) {
  std::lock_guard<std::mutex> lg(updateMutex);
  // An operation starts: its own progress page replaces the page left behind
  // (a confirmation must not stay up with "Yes" lit while it runs).
  if (type != EMPTY) page_hold_.Release();
  // The operation is over: its last printed line is no step of the next one
  // (the "Working" detail showed an old prompt until the first new line).
  if (type == EMPTY) last_step_.clear();
  if (progressBarType != type) {
    progressBarType = type;
  }
  progressScopeStart = 0;
  progressScopeSize = 0;
  progress = 0;
  update_progress_locked();
}

void ScreenRecoveryUI::ShowProgress(float portion, float seconds) {
  std::lock_guard<std::mutex> lg(updateMutex);
  progressBarType = DETERMINATE;
  progressScopeStart += progressScopeSize;
  progressScopeSize = portion;
  progressScopeTime = now();
  progressScopeDuration = seconds;
  progress = 0;
  update_progress_locked();
}

void ScreenRecoveryUI::SetProgress(float fraction) {
  std::lock_guard<std::mutex> lg(updateMutex);
  if (fraction < 0.0) fraction = 0.0;
  if (fraction > 1.0) fraction = 1.0;
  if (progressBarType == DETERMINATE && fraction > progress) {
    // Skip updates that aren't visibly different.
    int width = gr_get_width(progress_bar_empty_.get());
    float scale = width * progressScopeSize;
    if ((int)(progress * scale) != (int)(fraction * scale)) {
      progress = fraction;
      update_progress_locked();
    }
  }
}

void ScreenRecoveryUI::SetStage(int current, int max) {
  std::lock_guard<std::mutex> lg(updateMutex);
  stage = current;
  max_stage = max;
}

void ScreenRecoveryUI::PrintV(const char* fmt, bool copy_to_stdout, va_list ap) {
  std::string str;
  android::base::StringAppendV(&str, fmt, ap);

  if (copy_to_stdout) {
    fputs(str.c_str(), stdout);
  }

  std::lock_guard<std::mutex> lg(updateMutex);
  // The first error line of an install says why it stopped; the result shows it.
  if (first_error_.empty()) {
    for (const auto& piece : android::base::Split(str, "\n")) {
      std::string line = android::base::Trim(piece);
      if (sideload_status::IsErrorLine(line)) {
        first_error_ = line;
        break;
      }
    }
  }
  // Installation owns its steps explicitly. Keep recovery diagnostics in
  // the log and first_error_ without replacing the current install step.
  if (op_.kind() != operation::Kind::kInstall || op_.phase() != operation::Phase::kRunning) {
    RecordStepLocked(str);
  }
  if (text_rows_ > 0 && text_cols_ > 0) {
    for (const char* ptr = str.c_str(); *ptr != '\0'; ++ptr) {
      // A full row of ASCII art (installer banner, rule of '*') is cut with
      // "..." instead of wrapping the rest under it out of its columns.
      if (*ptr != '\n' && text_col_ >= WrapCols() && WrapCols() > 3 &&
          IsArtLine(std::string(text_[text_row_], text_col_))) {
        memcpy(text_[text_row_] + WrapCols() - 3, "...", 3);
        continue;
      }
      if (*ptr != '\n' && text_col_ >= WrapCols()) {
        // Wrap after the last space, '/', ',' or ':' of the row, so no word or
        // build id is split; a row without one is broken where it is full.
        char* row = text_[text_row_];
        const size_t sp = log_layout::WrapAt(row, text_col_);
        std::string carry = sp < text_col_ ? std::string(row + sp, text_col_ - sp) : std::string();
        row[carry.empty() ? text_col_ : sp] = '\0';
        text_row_ = (text_row_ + 1) % text_rows_;
        text_col_ = carry.copy(text_[text_row_], WrapCols());
      } else if (*ptr == '\n') {
        text_[text_row_][text_col_] = '\0';
        text_col_ = 0;
        text_row_ = (text_row_ + 1) % text_rows_;
      }
      if (*ptr != '\n') text_[text_row_][text_col_++] = *ptr;
    }
    text_[text_row_][text_col_] = '\0';
    update_screen_locked();
  }
}

void ScreenRecoveryUI::RecordStepLocked(const std::string& str) {
  for (size_t end = str.size(); end > 0;) {
    size_t start = str.rfind('\n', end - 1);
    start = start == std::string::npos ? 0 : start + 1;
    std::string line = android::base::Trim(str.substr(start, end - start));
    if (!line.empty() && !IsArtLine(line)) {
      last_step_ = line;
      op_.Step(line);
      break;
    }
    if (start == 0) break;
    end = start - 1;
  }
}

void ScreenRecoveryUI::InstallStatus(const std::string& line) {
  {
    std::lock_guard<std::mutex> lg(updateMutex);
    if (op_.kind() == operation::Kind::kInstall && op_.phase() == operation::Phase::kRunning) {
      RecordStepLocked(line);
    }
  }
  Print("%s\n", line.c_str());
}

void ScreenRecoveryUI::InstallerPrint(const std::string& line) {
  {
    std::lock_guard<std::mutex> lg(updateMutex);
    if (op_.kind() == operation::Kind::kInstall && op_.phase() == operation::Phase::kRunning) {
      RecordStepLocked(line);
      installer_out_.push_back(line);
      ++installer_gen_;
    }
  }
  Print("%s\n", line.c_str());  // the log and the LOG page keep everything
}

void ScreenRecoveryUI::Print(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  PrintV(fmt, true, ap);
  va_end(ap);
}

void ScreenRecoveryUI::PrintOnScreenOnly(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  PrintV(fmt, false, ap);
  va_end(ap);
}

void ScreenRecoveryUI::PutChar(char ch) {
  std::lock_guard<std::mutex> lg(updateMutex);
  if (ch != '\n') text_[text_row_][text_col_++] = ch;
  if (ch == '\n' || text_col_ >= WrapCols()) {
    text_col_ = 0;
    ++text_row_;
  }
}

void ScreenRecoveryUI::ClearText() {
  std::lock_guard<std::mutex> lg(updateMutex);
  text_col_ = 0;
  text_row_ = 0;
  for (size_t i = 0; i < text_rows_; ++i) {
    memset(text_[i], 0, text_cols_ + 1);
  }
}

static Point TouchPosition(const Point& p, int width, int height) {
  Point point;

  const auto scaleX = static_cast<double>(p.x()) / width;
  const auto scaleY = static_cast<double>(p.y()) / height;

  // Correct position for touch rotation
  switch (gr_touch_rotation()) {
    case GRRotation::NONE:
      point.x(width * scaleX);
      point.y(height * scaleY);
      break;
    case GRRotation::RIGHT:
      point.x(width * scaleY);
      point.y(height - (height * scaleX));
      break;
    case GRRotation::DOWN:
      point.x(width - (width * scaleX));
      point.y(height - (height * scaleY));
      break;
    case GRRotation::LEFT:
      point.x(width - (width * scaleY));
      point.y(height * scaleX);
      break;
  }

  // Correct position for overscan
  point.x(point.x() - gr_overscan_offset_x());
  point.y(point.y() - gr_overscan_offset_y());
  return point;
}

void ScreenRecoveryUI::ShowFile(FILE* fp) {
  {
    std::lock_guard<std::mutex> lg(updateMutex);
    page_hold_.Release();  // the file viewer draws the text buffer
  }
  // Match draw_menu_and_text_buffer_locked, which reserves the activity bar.
  int bottom, top;
  {
    std::lock_guard<std::mutex> lg(updateMutex);
    bottom = tiles_ && !fastbootd_logo_enabled_ ? kActivityTop : ScreenHeight();
    top = Styled() ? kPageTop : margin_height_;
  }
  const int height = bottom - top - margin_height_;
  if (height < 2 * char_height_ || text_cols_ == 0) return;
  const auto rows = std::min(text_rows_, static_cast<size_t>(height / char_height_));
  if (rows < 2) return;

  std::vector<off_t> offsets{ ftello(fp) };
  struct stat sb{};
  fstat(fileno(fp), &sb);
  for (;;) {
    // Read without holding the render lock. Publish a complete page in one go.
    std::vector<std::string> page(rows);
    for (size_t row = 0; row < rows - 1; ++row) {
      auto& line = page[row];
      while (line.size() < text_cols_) {
        const int ch = getc(fp);
        if (ch == EOF || ch == '\n') break;
        line.push_back(ch);
      }
      if (feof(fp) || ferror(fp)) break;
    }
    const off_t offset = ftello(fp);
    const bool end = feof(fp) || ferror(fp) || (sb.st_size > 0 && offset >= sb.st_size);
    std::string status;
    if (ferror(fp)) {
      status = "Read error";
    } else if (end) {
      status = "End";
    } else if (sb.st_size > 0 && offset >= 0) {
      status = std::to_string(static_cast<int>(100.0 * offset / sb.st_size)) + "%";
    }
    page.back() = "Left: prev | Center: close | Right: next  " + status;
    {
      std::lock_guard<std::mutex> lg(updateMutex);
      for (size_t row = 0; row < rows; ++row) {
        const auto count = page[row].copy(text_[row], text_cols_);
        text_[row][count] = '\0';
      }
      text_row_ = rows - 1;
      text_col_ = 0;
      update_screen_locked();
    }

    for (;;) {
      const auto evt = WaitInputEvent();
      if (evt.type() == EventType::EXTRA) {
        if (evt.key() == static_cast<int>(KeyError::INTERRUPTED)) return;
        continue;
      }
      int key;
      if (evt.type() == EventType::TOUCH) {
        const auto point = TouchPosition(evt.pos(), ScreenWidth(), ScreenHeight());
        if (point.y() >= bottom) continue;
        if (point.x() < ScreenWidth() / 3) key = KEY_PAGEUP;
        else if (point.x() >= 2 * ScreenWidth() / 3) key = KEY_PAGEDOWN;
        else return;
      } else {
        key = evt.key();
      }
      if (key == KEY_POWER || key == KEY_ENTER || key == KEY_BACKSPACE || key == KEY_BACK ||
          key == KEY_HOMEPAGE || key == KEY_ESC || key == KEY_LEFTMETA || key == KEY_RIGHTMETA) {
        return;
      }
      if (key == KEY_UP || key == KEY_VOLUMEUP || key == KEY_SCROLLUP || key == KEY_PAGEUP) {
        if (offsets.size() <= 1 || fseeko(fp, offsets[offsets.size() - 2], SEEK_SET)) continue;
        offsets.pop_back();
      } else {
        if (end) return;
        offsets.push_back(offset);
      }
      break;
    }
  }
}

void ScreenRecoveryUI::ShowFile(const std::string& filename) {
  std::unique_ptr<FILE, decltype(&fclose)> fp(fopen(filename.c_str(), "re"), fclose);
  if (!fp) {
    Print("  Unable to open %s: %s\n", filename.c_str(), strerror(errno));
    return;
  }
  // Styled pages read logs in the console viewer: drag, fling, keys.
  bool styled;
  {
    std::lock_guard<std::mutex> lg(updateMutex);
    styled = Styled() && tiles_ && !fastbootd_logo_enabled_;
  }
  if (styled) {
    fp.reset();
    ShowConsole(filename);
    return;
  }

  std::unique_lock<std::mutex> lock(updateMutex);
  char** old_text = text_;
  const auto old_text_col = text_col_;
  const auto old_text_row = text_row_;
  text_ = file_viewer_text_;
  for (size_t row = 0; row < text_rows_; ++row) text_[row][0] = '\0';
  text_col_ = text_row_ = 0;
  lock.unlock();

  ShowFile(fp.get());

  lock.lock();
  text_ = old_text;
  text_col_ = old_text_col;
  text_row_ = old_text_row;
}

std::unique_ptr<Menu> ScreenRecoveryUI::CreateMenu(
    const GRSurface* graphic_header, const std::vector<const GRSurface*>& graphic_items,
    const std::vector<std::string>& text_headers, const std::vector<std::string>& text_items,
    size_t initial_selection) const {
  // horizontal unusable area: margin width + menu indent
  size_t max_width = ScreenWidth() - margin_width_ - kMenuIndent;
  // vertical unusable area: margin height + title lines + helper message + high light bar.
  // It is safe to reserve more space.
  size_t max_height = ScreenHeight() - margin_height_ - char_height_ * (title_lines_.size() + 3);
  if (GraphicMenu::Validate(max_width, max_height, graphic_header, graphic_items)) {
    return std::make_unique<GraphicMenu>(graphic_header, graphic_items, initial_selection, *this);
  }

  fprintf(stderr, "Failed to initialize graphic menu, falling back to use the text menu.\n");

  return CreateMenu(text_headers, text_items, initial_selection);
}

std::unique_ptr<Menu> ScreenRecoveryUI::CreateMenu(const std::vector<std::string>& text_headers,
                                                   const std::vector<std::string>& text_items,
                                                   size_t initial_selection) const {
  int menu_char_width = MenuCharWidth();
  int menu_char_height = MenuCharHeight();
  int menu_cols = (ScreenWidth() - margin_width_*2 - kMenuIndent) / menu_char_width;
  bool wrap_selection = !HasThreeButtons() && !HasTouchScreen();
  return std::make_unique<TextMenu>(wrap_selection, menu_cols, text_headers, text_items,
                                    initial_selection, menu_char_height, *menu_draw_funcs_);
}

// Live console over the current page. Touch: upper half scrolls back, lower half
// forward, the back arrow or the Console button closes. Keys: volume scrolls,
// power or enter closes.
// The /data unlock prompt. Touch: the keys of the pad; keys: volume or arrows
// move the focus, power or enter presses it, digits and backspace type
// directly, back skips. Needs the styled 1080 x 2400 page; elsewhere it
// returns false and /data stays locked.
bool ScreenRecoveryUI::AskCredential(int kind, const std::string& title, const std::string& message,
                                     const std::string& error, int attempts, std::string* out) {
  const auto k = kind == 2 ? credential::Kind::kPattern : kind == 1 ? credential::Kind::kPassword
                                                                    : credential::Kind::kPin;
  if (!Styled()) return false;
  // Drop stale input only when the page first opens, and before it is drawn: on a
  // retry the page stayed up during the check, so taps made then are meant for it.
  if (attempts == 0) FlushKeys();
  {
    std::lock_guard<std::mutex> lg(updateMutex);
    cred_pad_ = credential::Pad();
    cred_pad_.kind = k;
    cred_title_ = title;
    cred_msg_ = message;
    cred_err_ = error;
    cred_attempts_ = attempts;
    // Keep the preview source (including an explicit switch to LOG),
    // but release foreground and gestures through retries and checking.
    if (command_preview_) console_open_ = false;
    cred_open_ = true;
    update_screen_locked();
  }
  credential::Result result = credential::Result::kNone;
  while (result == credential::Result::kNone) {
    const InputEvent evt = WaitInputEvent();
    std::lock_guard<std::mutex> lg(updateMutex);
    if (evt.type() == EventType::EXTRA) {
      if (evt.key() == static_cast<int>(KeyError::INTERRUPTED)) result = credential::Result::kSkip;
      continue;
    }
    const size_t typed = cred_pad_.entry.size();
    if (evt.type() == EventType::TOUCH) {
      const auto p = TouchPosition(evt.pos(), ScreenWidth(), ScreenHeight());
      result = cred_pad_.Press(cred_pad_.Hit(p.x(), p.y()));
    } else {
      const int key = evt.key();
      if (key == KEY_UP || key == KEY_VOLUMEUP || key == KEY_LEFT) cred_pad_.MoveFocus(-1);
      else if (key == KEY_DOWN || key == KEY_VOLUMEDOWN || key == KEY_RIGHT) cred_pad_.MoveFocus(1);
      else if (key == KEY_POWER || key == KEY_ENTER) result = cred_pad_.Press(cred_pad_.focus);
      else if (key == KEY_BACK || key == KEY_ESC) result = credential::Result::kSkip;
      else if (key == KEY_BACKSPACE && !cred_pad_.entry.empty()) cred_pad_.entry.pop_back();
      else if (k != credential::Kind::kPattern && key >= KEY_1 && key <= KEY_0)
        cred_pad_.entry += key == KEY_0 ? '0' : static_cast<char>('1' + key - KEY_1);
    }
    if (cred_pad_.entry.size() > typed) cred_err_.clear();  // typing again clears the last error
    update_screen_locked();
  }
  std::lock_guard<std::mutex> lg(updateMutex);
  const bool submit = result == credential::Result::kSubmit;
  if (submit) *out = cred_pad_.entry;
  cred_pad_.Wipe();
  if (submit) {
    // The page stays up while the secret is checked; EndCredential() or the next
    // AskCredential() follows.
    cred_pad_ = credential::Pad();
    cred_pad_.kind = k;
    cred_msg_ = "Checking...";
    cred_err_.clear();
  } else {
    cred_open_ = false;
    if (command_preview_) console_open_ = install_console_;
  }
  update_screen_locked();
  return submit;
}

// Runs on the input thread: a pattern drawn by dragging over the dots. Lifting
// the finger submits it (as on the lock screen); too short a line starts over.
bool ScreenRecoveryUI::OnTouchPath(const Point& raw, int phase) {
  bool submit = false;
  {
    std::lock_guard<std::mutex> lg(updateMutex);
    if (!cred_open_ || cred_pad_.kind != credential::Kind::kPattern) return false;
    const auto p = TouchPosition(raw, ScreenWidth(), ScreenHeight());
    const bool on_dot = cred_pad_.Trace(p.x(), p.y(), phase == 0);
    if (phase == 0 && !on_dot) return false;  // a tap on Clear, OK or Skip
    if (phase == 0) cred_err_.clear();
    if (phase == 2) {
      if (cred_pad_.Ready()) {
        cred_pad_.focus = cred_pad_.OkIndex();
        submit = true;
      } else {
        cred_pad_.entry.clear();
        cred_err_ = "Connect at least 4 dots";
      }
    }
    update_screen_locked();
  }
  if (submit) EnqueueKey(KEY_ENTER);
  return true;
}

// This command is the first install after boot. ShowText and EndCredential
// both draw immediately, so give them the installer surface before either
// flip. On cancellation/setup failure the following ShowText shows the error.
void ScreenRecoveryUI::CommandInstallPreview(bool enabled) {
  std::lock_guard<std::mutex> lg(updateMutex);
  if (enabled && Styled() && !console_open_) {
    command_preview_ = console_open_ = install_console_ = true;
    console_title_ = "CONSOLE";
    console_lines_.clear();
    console_bg_key_.clear();
  } else if (!enabled && command_preview_) {
    command_preview_ = console_open_ = install_console_ = false;
    console_lines_.clear();
    console_size_ = -1;
    console_read_at_ = 0;
  }
}

void ScreenRecoveryUI::EndCredential() {
  std::lock_guard<std::mutex> lg(updateMutex);
  if (!cred_open_) return;
  cred_pad_.Wipe();
  cred_open_ = false;
  if (command_preview_) console_open_ = install_console_;
  update_screen_locked();
}

bool ScreenRecoveryUI::InstallPageLocked() const {
  return install_console::InputThreadHandles(Styled() && max_stage == -1 && tiles_ && !fastbootd_logo_enabled_,
                                             menu_ != nullptr, picker_ || cred_open_ || HasDashboard(),
                                             ReaderWaiting(), console_open_, install_console_);
}

// The console over the install page, opened and closed on the input thread
// (ShowConsole's own loop needs the main thread, which runs the installer).
// The same controls as ShowConsole: the Console button or power with volume
// up opens it; the button, the back arrow, power or back close it; volume scrolls.
bool ScreenRecoveryUI::OnInstallInput(const InputEvent& evt) {
  std::lock_guard<std::mutex> lg(updateMutex);
  if (!InstallPageLocked()) return false;
  install_console::Input in;
  if (evt.type() == EventType::TOUCH) {
    const auto p = TouchPosition(evt.pos(), ScreenWidth(), ScreenHeight());
    in.touch = true;
    in.on_button = theme_.is_default() ? InConsoleButton(p.x(), p.y()) : theme::PageConsoleOf(theme_).in(p.x(), p.y());
    in.on_back = p.x() >= kBackX && p.x() <= kBackX + kBackSize && p.y() >= kBackY && p.y() <= kBackY + kBackSize;
    in.on_pill = console_pill_w_ && p.x() >= console_pill_x_ && p.x() <= console_pill_x_ + console_pill_w_ &&
                 p.y() >= console_pill_y_ - 20 && p.y() <= console_pill_y_ + console_pill_h_ + 20;
    in.in_page = p.y() >= kPageTop && p.y() < kActivityTop;
    in.upper = p.y() < (kPageTop + kActivityTop) / 2;
  } else if (evt.type() == EventType::KEY) {
    in.key = evt.key();
    if (in.key == KEY_POWER) in.volup_held = IsKeyPressed(KEY_VOLUMEUP);
  } else {
    return false;
  }
  int delta = 0;
  const auto act = install_console::Decide(console_open_, !ReaderWaiting(), in, std::max(1, console_rows_ - 2), &delta);
  auto reset = [this] {
    console_bg_uses_ = 0;  // the buffers hold the hero
    console_scroll_ = 0;
    console_px_ = 0;
    fling_v_ = 0;
    console_lines_.clear();
    console_size_ = -1;
    console_read_at_ = 0;
  };
  switch (act) {
    case install_console::Act::kPass: return false;
    case install_console::Act::kSwallow: return true;
    case install_console::Act::kOpen:
      reset();
      console_log_ = "/tmp/recovery.log";
      console_title_ = "CONSOLE";
      console_open_ = install_console_ = true;
      break;
    case install_console::Act::kClose:
      reset();
      console_open_ = install_console_ = false;
      break;
    case install_console::Act::kJump:
      fling_v_ = 0;
      console_px_ = 0;
      break;
    case install_console::Act::kScroll:
      fling_v_ = 0;
      console_px_ += delta * console_line_h_;  // DrawConsole clamps
      break;
  }
  update_screen_locked();
  return true;
}

void ScreenRecoveryUI::ShowConsole(const std::string& path, bool refreshable) {
  std::string live_log;
  {
    std::lock_guard<std::mutex> lg(updateMutex);
    if (refreshable && SideloadWakePending()) return;
    live_log = console_log_;
    if (!path.empty()) {
      console_log_ = path;
      const size_t slash = path.find_last_of('/');
      console_title_ = path.substr(slash == std::string::npos ? 0 : slash + 1, 32);
    }
    console_open_ = true;
    console_bg_uses_ = 0;  // the buffers hold another page
    console_scroll_ = 0;
    console_px_ = 0;
    fling_v_ = 0;
    console_lines_.clear();
    console_size_ = -1;
    console_read_at_ = 0;
    update_screen_locked();
  }
  for (;;) {
    InputEvent evt = refreshable ? WaitForInput(true) : WaitInputEvent();
    if (refreshable && SideloadWakePending()) break;
    int page;
    {
      std::lock_guard<std::mutex> lg(updateMutex);
      page = std::max(1, console_rows_ - 2);
    }
    int delta = 0;
    if (evt.type() == EventType::EXTRA) {
      if (evt.key() == static_cast<int>(KeyError::INTERRUPTED)) break;
      continue;
    } else if (evt.type() == EventType::TOUCH) {
      const auto p = TouchPosition(evt.pos(), ScreenWidth(), ScreenHeight());
      if ((theme_.is_default() ? InConsoleButton(p.x(), p.y()) : theme::PageConsoleOf(theme_).in(p.x(), p.y())) ||
          (p.x() >= kBackX && p.x() <= kBackX + kBackSize && p.y() >= kBackY &&
           p.y() <= kBackY + kBackSize))
        break;
      bool jump;
      {
        std::lock_guard<std::mutex> lg(updateMutex);
        jump = console_pill_w_ && p.x() >= console_pill_x_ && p.x() <= console_pill_x_ + console_pill_w_ &&
               p.y() >= console_pill_y_ - 20 && p.y() <= console_pill_y_ + console_pill_h_ + 20;
        if (jump) {
          fling_v_ = 0;
          console_px_ = 0;  // back to following new output
          update_screen_locked();
        }
      }
      if (jump) continue;
      if (p.y() >= kPageTop && p.y() < kActivityTop) delta = p.y() < (kPageTop + kActivityTop) / 2 ? page : -page;
    } else {
      const int key = evt.key();
      if (key == KEY_POWER || key == KEY_ENTER || key == KEY_BACK || key == KEY_ESC) break;
      if (key == KEY_UP || key == KEY_VOLUMEUP) delta = 4;
      if (key == KEY_DOWN || key == KEY_VOLUMEDOWN) delta = -4;
      if (key == KEY_PAGEUP) delta = page;
      if (key == KEY_PAGEDOWN) delta = -page;
    }
    if (delta) {
      std::lock_guard<std::mutex> lg(updateMutex);
      fling_v_ = 0;
      console_px_ += delta * console_line_h_;  // DrawConsole clamps
      update_screen_locked();
    }
  }
  FlushKeys();
  std::lock_guard<std::mutex> lg(updateMutex);
  if (install_console_) return;  // the listener took over during ShowConsole
  console_open_ = false;
  fling_v_ = 0;
  console_log_ = live_log;
  console_title_ = "CONSOLE";
  console_lines_.clear();
  console_size_ = -1;
  update_screen_locked();
}

// Finger drags. The console scrolls by pixels with the finger and flings on
// release; menus keep stepping by rows (ui.cpp) and get a fling of row steps.
// Runs on the input thread: it only records the motion, the progress thread draws.
bool ScreenRecoveryUI::OnDrag(int dy, bool release, double velocity) {
  const double asked = now();
  std::lock_guard<std::mutex> lg(updateMutex);
  {
    const double w = now() - asked;
    g_fs.input_wait += w;
    g_fs.input_wait_max = std::max(g_fs.input_wait_max, w);
    ++g_fs.inputs;
  }
  fling_t_ = now();
  velocity = std::clamp(velocity, -9000.0, 9000.0);
  if (console_open_ && Styled()) {
    if (release) {
      fling_v_ = std::abs(velocity) > 150 ? velocity : 0;
    } else {
      fling_v_ = 0;
      console_px_ += dy;  // finger down shows older lines
      drag_dirty_ = true;
    }
    return true;
  }
  // The theme gallery follows the finger and flings like the console.
  if (picker_ && Styled()) {
    if (release) {
      picker_fling_v_ = std::abs(velocity) > 150 ? velocity : 0;
    } else {
      picker_fling_v_ = 0;
      if (theme_picker::OnDrag(*picker_, dy)) drag_dirty_ = true;
    }
    return true;
  }
  // Long menus and file lists follow the finger by pixels too.
  if (menu_ && !menu_->IsDashboard() && menu_->Scrollable()) {
    if (release) {
      menu_fling_v_ = std::abs(velocity) > 150 ? velocity : 0;
    } else {
      menu_fling_v_ = 0;
      if (menu_->ScrollPixels(dy)) drag_dirty_ = true;
    }
    return true;
  }
  menu_fling_v_ = 0;
  return false;
}

// One step of drag and fling motion; called by the progress thread under updateMutex.
void ScreenRecoveryUI::StepFling(double t) {
  const double dt = std::clamp(t - fling_t_, 0.0, 0.1);
  fling_t_ = t;
  if (console_open_ && fling_v_ != 0) {
    const double before = console_px_;
    console_px_ += fling_v_ * dt;
    fling_v_ *= std::exp(-4.0 * dt);
    if (std::abs(fling_v_) < 40) fling_v_ = 0;
    drag_dirty_ = true;
    if (console_px_ < 0) console_px_ = 0, fling_v_ = 0;
    if (before == console_px_) fling_v_ = 0;
  }
  if (drag_dirty_) {
    // Only mark the frame: the progress loop draws it once. Drawing here as well
    // made every drag frame two full redraws and two flips.
    drag_dirty_ = false;
    motion_frame_ = true;
  }
  if (menu_fling_v_ != 0 && menu_) {
    menu_fling_px_ += menu_fling_v_ * dt;
    menu_fling_v_ *= std::exp(-4.0 * dt);
    const int step = static_cast<int>(menu_fling_px_);
    menu_fling_px_ -= step;
    if (step && !menu_->ScrollPixels(step)) menu_fling_v_ = 0;  // reached an end
    if (std::abs(menu_fling_v_) < 40) menu_fling_v_ = 0;
    if (step) motion_frame_ = true;
  }
  if (picker_fling_v_ != 0 && picker_) {
    picker_fling_px_ += picker_fling_v_ * dt;
    picker_fling_v_ *= std::exp(-4.0 * dt);
    const int step = static_cast<int>(picker_fling_px_);
    picker_fling_px_ -= step;
    if (step && !theme_picker::OnDrag(*picker_, step)) picker_fling_v_ = 0;  // reached an end
    if (std::abs(picker_fling_v_) < 40) picker_fling_v_ = 0;
    if (step) motion_frame_ = true;
  }
}

int ScreenRecoveryUI::SelectMenu(int sel) {
  std::lock_guard<std::mutex> lg(updateMutex);
  if (menu_) {
    int old_sel = menu_->selection();
    sel = menu_->Select(sel);

    if (sel != old_sel) {
      update_screen_locked();
    }
  }
  return sel;
}

int ScreenRecoveryUI::SelectMenu(const Point& p) {
  const auto point = TouchPosition(p, ScreenWidth(), ScreenHeight());
  int new_sel = Device::kNoAction;
  std::lock_guard<std::mutex> lg(updateMutex);
  if (menu_) {
    if (HasDashboard()) {
      // The theme's layout table; index 9 is the console button (ShowMenu).
      int index = theme_.is_default() ? custom::hit(point.x(), point.y())
                                      : theme::Hit(theme::HomeGeometry(theme_), point.x(), point.y());
      if (index < 0 || index > 8) return Device::kNoAction;
      return menu_->Select(index);
    }
    if (tiles_ && !fastbootd_logo_enabled_ && point.y() >= kActivityTop) return Device::kNoAction;
    if (!menu_->IsMain() && Styled()) {
      if (point.x() >= kBackX && point.x() <= kBackX + kBackSize && point.y() >= kBackY &&
          point.y() <= kBackY + kBackSize) {
        return Device::kGoBack;
      }
    } else if (!menu_->IsMain()) {
      // Back arrow hitbox
      const static int logo_width = gr_get_width(lineage_logo_.get());
      const static int logo_height = gr_get_height(lineage_logo_.get());
      const static int icon_w = gr_get_width(back_icon_.get());
      const static int icon_h = gr_get_height(back_icon_.get());
      const static int centered_x = ScreenWidth() / 2 - logo_width / 2;
      const static int icon_x = centered_x / 2 - icon_w / 2;
      const static int icon_y = margin_height_ + logo_height / 2 - icon_h / 2;

      if (point.x() >= icon_x && point.x() <= icon_x + icon_w &&
          point.y() >= icon_y && point.y() <= icon_y + icon_h) {
        return Device::kGoBack;
      }
    }

    const int menu_item_height = MenuItemHeight();
    const int menu_item_height_with_spacing = menu_item_height + MenuItemSpacing();

    // Only a row DrawItems drew can be hit (menu_rows.h).
    const int relative_sel = menu_rows::RowAt(
        point.y(), menu_start_y_, menu_item_height_with_spacing, menu_item_height,
        menu_->PixelOffset(), static_cast<int>(menu_->DisplayRows()),
        static_cast<int>(menu_->ItemsCount() - menu_->ShownFrom()));
    if (relative_sel >= 0) {
      int old_sel = menu_->selection();
      new_sel = menu_->SelectVisible(relative_sel);
      if (new_sel != -1 && new_sel != old_sel) {
        update_screen_locked();
      }
    }
  }
  return new_sel;
}

int ScreenRecoveryUI::ScrollMenu(int updown) {
  std::lock_guard<std::mutex> lg(updateMutex);
  int sel = Device::kNoAction;
  if (menu_) {
    sel = menu_->Scroll(updown);
    update_screen_locked();
  }
  return sel;
}

size_t ScreenRecoveryUI::ShowMenu(std::unique_ptr<Menu>&& menu, bool menu_only,
                                  const std::function<int(int, bool)>& key_handler,
                                  bool refreshable) {
  // Throw away keys pressed previously, so user doesn't accidentally trigger menu items.
  FlushKeys();

  // If there is a key interrupt in progress, return KeyError::INTERRUPTED without starting the
  // menu.
  if (IsKeyInterrupted()) return static_cast<size_t>(KeyError::INTERRUPTED);

  CHECK(menu != nullptr);

  // Starts and displays the menu
  {
    std::lock_guard<std::mutex> lg(updateMutex);
    if (refreshable && SideloadWakePending()) return static_cast<size_t>(Device::kDoSideload);
    if (refreshable) EnterSideloadWaitingLocked();
    // Retire the installer overlay before the menu's first frame. Otherwise
    // dashboard taps hit invisible tiles and prompts stay behind the console.
    if (install_console::EnterMenu(console_open_, install_console_)) {
      fling_v_ = 0;
      drag_dirty_ = false;
      console_px_ = 0;
      console_scroll_ = 0;
      console_lines_.clear();
      console_size_ = -1;
      console_read_at_ = 0;
    }
    // The new page replaces the held one in the same complete frame.
    page_hold_.Release();
    menu_ = std::move(menu);
    update_screen_locked();
  }

  int selected = menu_->selection();
  int chosen_item = -1;
  while (chosen_item < 0) {
    InputEvent evt = refreshable ? WaitForInput(true) : WaitInputEvent();
    if (refreshable && SideloadWakePending() && evt.type() == EventType::KEY && evt.key() == KEY_AGAIN) {
      chosen_item = Device::kDoSideload;
      break;
    }
    if (evt.type() == EventType::EXTRA) {
      if (evt.key() == static_cast<int>(KeyError::INTERRUPTED)) {
        // WaitKey() was interrupted.
        return static_cast<size_t>(KeyError::INTERRUPTED);
      }
      if (evt.key() == static_cast<int>(KeyError::TIMED_OUT)) {  // WaitKey() timed out.
        if (WasTextEverVisible()) {
          continue;
        } else {
          LOG(INFO) << "Timed out waiting for key input; rebooting.";
          std::lock_guard<std::mutex> lg(updateMutex);
          menu_.reset();
          update_screen_locked();
          return static_cast<size_t>(KeyError::TIMED_OUT);
        }
      }
    }

    // Console: the Activity panel button, or power while volume up is held.
    if (Styled() && tiles_ && !fastbootd_logo_enabled_) {
      bool open_console = false;
      if (evt.type() == EventType::TOUCH) {
        const auto p = TouchPosition(evt.pos(), ScreenWidth(), ScreenHeight());
        std::lock_guard<std::mutex> lg(updateMutex);
        open_console = HasDashboard() && !theme_.is_default()
                           ? theme::HomeGeometry(theme_).console.in(p.x(), p.y())
                           : theme_.is_default() ? InConsoleButton(p.x(), p.y())
                                                 : theme::PageConsoleOf(theme_).in(p.x(), p.y());
      } else if (evt.type() == EventType::KEY) {
        open_console = evt.key() == KEY_POWER && IsKeyPressed(KEY_VOLUMEUP);
      }
      if (open_console) {
        ShowConsole("", refreshable);
        continue;
      }
    }

    int action = Device::kNoAction;
    if (evt.type() == EventType::TOUCH) {
      int touch_sel = SelectMenu(evt.pos());
      if (touch_sel < 0) {
        action = touch_sel;
      } else {
        action = Device::kInvokeItem;
        selected = touch_sel;
      }
    } else {
      bool visible = IsTextVisible();
      action = key_handler(evt.key(), visible);
    }

    if (action < 0) {
      switch (action) {
        case Device::kHighlightUp:
          selected = SelectMenu(--selected);
          break;
        case Device::kHighlightDown:
          selected = SelectMenu(++selected);
          break;
        case Device::kHighlightFirst:
          selected = SelectMenu(0);
          break;
        case Device::kHighlightLast:
          selected = SelectMenu(menu_->ItemsCount() - 1);
          break;
        case Device::kScrollUp:
          selected = ScrollMenu(-1);
          break;
        case Device::kScrollDown:
          selected = ScrollMenu(1);
          break;
        case Device::kInvokeItem:
          if (selected < 0) {
            chosen_item = Device::kGoBack;
          } else {
            chosen_item = selected;
          }
          break;
        case Device::kNoAction:
          break;
        case Device::kGoBack:
          chosen_item = Device::kGoBack;
          break;
        case Device::kGoHome:
          chosen_item = Device::kGoHome;
          break;
        case Device::kDoSideload:
          chosen_item = Device::kDoSideload;
          break;
        case Device::kRefresh:
          if (refreshable) {
            chosen_item = Device::kRefresh;
          }
          break;
      }
    } else if (!menu_only) {
      chosen_item = action;
    }

    if (chosen_item == Device::kGoBack || chosen_item == Device::kGoHome ||
        chosen_item == Device::kDoSideload || chosen_item == Device::kRefresh) {
      break;
    }
  }

  std::lock_guard<std::mutex> lg(updateMutex);
  // Keep the page on screen until the next one is ready (page_hold.h).
  if (Styled()) page_hold_.Leave(&menu_);
  else menu_.reset();
  return chosen_item;
}

size_t ScreenRecoveryUI::ShowMenu(const std::vector<std::string>& headers,
                                  const std::vector<std::string>& items, size_t initial_selection,
                                  bool menu_only,
                                  const std::function<int(int, bool)>& key_handler,
                                  bool refreshable) {
  // Navigable menus (not menu_only confirmations) come back on the row the
  // user left them on, so going back does not jump to the top.
  const std::string sig = menu_only ? std::string() : page_hold::Signature(headers, items);
  if (!menu_only && initial_selection == 0) {
    const int remembered = page_hold_.Recall(sig, 0);
    if (remembered >= 0 && static_cast<size_t>(remembered) < items.size()) initial_selection = remembered;
  }
  auto menu = CreateMenu(headers, items, initial_selection);
  if (menu == nullptr) {
    return initial_selection;
  }

  const size_t chosen = ShowMenu(std::move(menu), menu_only, key_handler, refreshable);
  if (!menu_only) {
    if (chosen < items.size()) page_hold_.Remember(sig, static_cast<int>(chosen));
    else if (chosen == static_cast<size_t>(Device::kGoBack)) page_hold_.Forget(sig);
  }
  return chosen;
}

size_t ScreenRecoveryUI::ShowPromptWipeDataMenu(const std::vector<std::string>& backup_headers,
                                                const std::vector<std::string>& backup_items,
                                                const std::function<int(int, bool)>& key_handler) {
  auto wipe_data_menu = CreateMenu(backup_headers, backup_items, 0);
  if (wipe_data_menu == nullptr) {
    return 0;
  }

  return ShowMenu(std::move(wipe_data_menu), true, key_handler);
}

size_t ScreenRecoveryUI::ShowPromptWipeDataConfirmationMenu(
    const std::vector<std::string>& backup_headers, const std::vector<std::string>& backup_items,
    const std::function<int(int, bool)>& key_handler) {
  auto confirmation_menu =
      CreateMenu(wipe_data_confirmation_text_.get(),
                 { cancel_wipe_data_text_.get(), factory_data_reset_text_.get() }, backup_headers,
                 backup_items, 0);
  if (confirmation_menu == nullptr) {
    return 0;
  }

  return ShowMenu(std::move(confirmation_menu), true, key_handler);
}

bool ScreenRecoveryUI::IsTextVisible() {
  std::lock_guard<std::mutex> lg(updateMutex);
  int visible = show_text;
  return visible;
}

bool ScreenRecoveryUI::WasTextEverVisible() {
  std::lock_guard<std::mutex> lg(updateMutex);
  int ever_visible = show_text_ever;
  return ever_visible;
}

void ScreenRecoveryUI::ShowText(bool visible) {
  std::lock_guard<std::mutex> lg(updateMutex);
  // A real switch (graphics page <-> text) drops the held page; ShowText(true)
  // while text is already up changes nothing and must not flash the log.
  if (show_text != visible) page_hold_.Release();
  show_text = visible;
  if (show_text) show_text_ever = true;
  update_screen_locked();
}

void ScreenRecoveryUI::Redraw() {
  std::lock_guard<std::mutex> lg(updateMutex);
  update_screen_locked();
}

void ScreenRecoveryUI::KeyLongPress(int) {
  // Redraw so that if we're in the menu, the highlight
  // will change color to indicate a successful long press.
  Redraw();
}

void ScreenRecoveryUI::SetLocale(const std::string& new_locale) {
  locale_ = new_locale;
  rtl_locale_ = false;

  if (!new_locale.empty()) {
    size_t separator = new_locale.find('-');
    // lang has the language prefix prior to the separator, or full string if none exists.
    std::string lang = new_locale.substr(0, separator);

    // A bit cheesy: keep an explicit list of supported RTL languages.
    if (lang == "ar" ||  // Arabic
        lang == "fa" ||  // Persian (Farsi)
        lang == "he" ||  // Hebrew (new language code)
        lang == "iw" ||  // Hebrew (old language code)
        lang == "ur") {  // Urdu
      rtl_locale_ = true;
    }
  }
}

int ScreenRecoveryUI::SetSwCallback(int code, int value) {
  if (!is_graphics_available) { return -1; }
  if (code > SW_MAX) { return -1; }
  if (code != SW_LID) { return 0; }

  /* detect dual display */
  if (!gr_has_multiple_connectors()) { return -1; }

  // The input thread: the progress thread may be drawing, so one lock for the
  // blank frame, and both buffers owe a full frame afterwards.
  std::unique_lock<std::mutex> lk(updateMutex);
  /* turn off all screen */
  gr_fb_blank(true, DirectRenderManager::DRM_INNER);
  gr_fb_blank(true, DirectRenderManager::DRM_OUTER);
  gr_color(0, 0, 0, 255);
  gr_clear();

  /* turn on the screen */
  gr_fb_blank(false, value);
  TimedFlip();
  full_pending_ = 2;

  /* set the retation */
  std::string rotation_str;
  if (value == DirectRenderManager::DRM_OUTER) {
    rotation_str =
      android::base::GetProperty("ro.minui.second_rotation", "ROTATION_NONE");
  } else {
    rotation_str =
      android::base::GetProperty("ro.minui.default_rotation", "ROTATION_NONE");
  }

  if (rotation_str == "ROTATION_RIGHT") {
    gr_rotate(GRRotation::RIGHT);
  } else if (rotation_str == "ROTATION_DOWN") {
    gr_rotate(GRRotation::DOWN);
  } else if (rotation_str == "ROTATION_LEFT") {
    gr_rotate(GRRotation::LEFT);
  } else {  // "ROTATION_NONE" or unknown string
    gr_rotate(GRRotation::NONE);
  }
  lk.unlock();
  Redraw();

  return 0;
}
