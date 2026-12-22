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

#ifndef RECOVERY_SCREEN_UI_H
#define RECOVERY_SCREEN_UI_H

#include "recovery_ui/install_console.h"
#include "recovery_ui/operation.h"
#include "../../custom_home.h"
#include <stdio.h>

#include <atomic>
#include <functional>
#include <memory>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "ui.h"
#include "../../page_hold.h"
#include "recovery_ui/shot_request.h"
#include "recovery_ui/lab_ui.h"
#include "recovery_ui/theme_picker.h"
#include "../../theme.h"
#include "credential_pad.h"

struct GRFont;

// From minui/minui.h.
class GRSurface;

enum class UIElement {
  BATTERY_LOW,
  HEADER,
  MENU,
  MENU_BG,
  MENU_SEL_BG,
  MENU_SEL_BG_ACTIVE,
  MENU_SEL_FG,
  SCROLLBAR,
  LOG,
  TEXT_FILL,
  INFO
};

// Interface to draw the UI elements on the screen.
class DrawInterface {
 public:
  virtual ~DrawInterface() = default;

  // Sets the color to the predefined value for |element|.
  virtual void SetColor(UIElement element) const = 0;

  // Draws a highlight bar at (x, y) - (x + width, y + height).
  virtual void DrawHighlightBar(int x, int y, int width, int height) const = 0;

  // Draws a horizontal rule at Y. Returns the offset it should be moving along Y-axis.
  virtual int DrawHorizontalRule(int y) const = 0;

  // Draws a vertical line from y to y + height, on the right of the screen.
  virtual void DrawScrollBar(int y, int height) const = 0;

  // Draws a line of text. Returns the offset it should be moving along Y-axis.
  virtual int DrawTextLine(int x, int y, const std::string& line, bool bold) const = 0;

  // Draws surface portion (sx, sy, w, h) at screen location (dx, dy).
  virtual void DrawSurface(const GRSurface* surface, int sx, int sy, int w, int h, int dx,
                           int dy) const = 0;

  // Draws rectangle at (x, y) - (x + w, y + h).
  virtual void DrawFill(int x, int y, int w, int h) const = 0;

  // Draws given surface (surface->pixel_bytes = 1) as text at (x, y).
  virtual void DrawTextIcon(int x, int y, const GRSurface* surface) const = 0;

  // Draws multiple text lines. Returns the offset it should be moving along Y-axis.
  virtual int DrawTextLines(int x, int y, const std::vector<std::string>& lines) const = 0;

  // Similar to DrawTextLines() to draw multiple text lines, but additionally wraps long lines. It
  // keeps symmetrical margins of 'x' at each end of a line. Returns the offset it should be moving
  // along Y-axis.
  virtual int DrawWrappedTextLines(int x, int y, const std::vector<std::string>& lines) const = 0;

  virtual int MenuCharHeight() const = 0;
  virtual int MenuCharWidth() const = 0;
  virtual int MenuItemPadding() const = 0;
  virtual int MenuItemSpacing() const = 0;
  virtual int MenuItemHeight() const = 0;
  // Draws the text of a menu item inside its highlight bar (x, y, w, h), fitted to
  // it. Returns false to fall back to a plain DrawTextLine.
  virtual bool DrawItemText(int /* x */, int /* y */, int /* w */, int /* h */,
                            const std::string& /* item */, bool /* selected */) const {
    return false;
  }
  // The menu scrolls (a scroll bar at the right edge): rows keep clear of it.
  virtual void RowsScroll(bool /* scrolls */) const {}
};

// Interface for classes that maintain the menu selection and display.
class Menu {
 public:
  virtual ~Menu() = default;
  // Returns the current menu selection.
  int selection() const;
  // Sets the current selection to |sel|. Handle the overflow cases depending on if the menu is
  // scrollable.
  virtual int Select(int sel) = 0;
  // Select by index within the currently visible items.
  // Matches Select() if not scrollable
  virtual int SelectVisible(int relative_sel) = 0;
  // Scroll the menu by updown, if scrollable
  virtual int Scroll(int updown) = 0;
  // Displays the menu headers on the screen at offset x, y
  virtual int DrawHeader(int x, int y) const = 0;
  // Iterates over the menu items and displays each of them at offset x, y.
  virtual int DrawItems(int x, int y, int screen_width, bool long_press) const = 0;
  virtual size_t ItemsCount() const = 0;
  virtual bool IsMain() const = 0;
  virtual bool IsDashboard() const { return false; }
  // Text of an item, empty for menus without text items (no RTTI on device).
  virtual std::string TextItem(size_t /* index */) const { return {}; }
  // Header lines of a text menu, empty for graphic menus.
  virtual std::vector<std::string> TextHeaders() const { return {}; }
  virtual void SetMenuHeight(int height) = 0;
  // Moves a scrollable menu by |dy| screen pixels (finger down shows earlier items).
  // Returns false when nothing moved: not scrollable, or already at that end.
  virtual bool ScrollPixels(int /* dy */) { return false; }
  // Pixels the first visible row is scrolled past the top of the menu area.
  virtual int PixelOffset() const { return 0; }
  virtual bool Scrollable() const { return false; }
  // Rows the menu area holds and the first item shown in it (touch hit test).
  virtual size_t DisplayRows() const { return ItemsCount(); }
  virtual size_t ShownFrom() const { return 0; }

 protected:
  Menu(size_t initial_selection, const DrawInterface& draw_func);
  // Current menu selection.
  int selection_;
  // Reference to the class that implements all the draw functions.
  const DrawInterface& draw_funcs_;
};

// This class uses strings as the menu header and items.
class TextMenu : public Menu {
 public:
  // Constructs a Menu instance with the given |headers|, |items| and properties. Sets the initial
  // selection to |initial_selection|.
  TextMenu(bool wrappable, size_t max_length,
           const std::vector<std::string>& headers, const std::vector<std::string>& items,
           size_t initial_selection, int char_height, const DrawInterface& draw_funcs);

  int Select(int sel) override;
  int SelectVisible(int relative_sel) override;
  int Scroll(int updown) override;
  int DrawHeader(int x, int y) const override;
  int DrawItems(int x, int y, int screen_width, bool long_press) const override;
  size_t ItemsCount() const override;
  bool ScrollPixels(int dy) override;
  int PixelOffset() const override { return offset_px_; }
  size_t DisplayRows() const override { return calibrated_height_ ? max_display_items_ : ItemsCount(); }
  size_t ShownFrom() const override { return MenuStart(); }
  bool Scrollable() const override { return calibrated_height_ && ItemsCount() > max_display_items_; }

  bool IsMain() const override {
    // Main menus have no headers
    return text_headers_.size() == 0;
  }

  bool IsDashboard() const override {
    static const std::vector<std::string> home{
        "Install", "Wipe", "Backup", "Restore", "Mount", "Files", "Advanced", "Reboot", "Activity logs"};
    return IsMain() && text_items_ == home;
  }

  bool wrappable() const {
    return wrappable_;
  }

  // Returns the index of the first menu item.
  size_t MenuStart() const;

  // Returns the index of the last menu item + 1.
  size_t MenuEnd() const;

  // Menu example:
  // info:                           Lineage Recovery
  //                                 ....
  // help messages:                  Swipe up/down to move
  //                                 Swipe left/right to select
  // empty line (horizontal rule):
  // menu headers:                   Select file to view
  // menu items:                     /cache/recovery/last_log
  //                                 /cache/recovery/last_log.1
  //                                 /cache/recovery/last_log.2
  //                                 ...
  const std::vector<std::string>& text_headers() const;
  std::string TextItem(size_t index) const override;
  std::vector<std::string> TextHeaders() const override { return text_headers_; }

  // Checks if the menu items fit vertically on the screen. Returns true and set the
  // |cur_selection_str| if the items exceed the screen limit.
  bool ItemsOverflow(std::string* cur_selection_str) const;

  // The number of displayable items is only known after we started drawing the menu (to consider logo, header, etc.)
  // Make it settable after the menu is created
  void SetMenuHeight(int height) override {
    if (!calibrated_height_) {
      max_display_items_ = (height + draw_funcs_.MenuItemSpacing()) /
                           (draw_funcs_.MenuItemHeight() + draw_funcs_.MenuItemSpacing());
      menu_start_ = std::max(0, (int)selection_ - (int)max_display_items_ + 1);
      calibrated_height_ = true;
    }
  }

 private:
  // The menu is scrollable to display more items. Used on wear devices who have smaller screens.
  const bool wrappable_;
  // Did we compute our max height already?
  bool calibrated_height_;
  // The max number of menu items to fit vertically on a screen.
  size_t max_display_items_;
  // The length of each item to fit horizontally on a screen.
  const size_t max_item_length_;
  // The menu headers.
  std::vector<std::string> text_headers_;
  // The actual menu items trimmed to fit the given properties.
  std::vector<std::string> text_items_;
  // The first item to display on the screen.
  size_t menu_start_;
  // Sub-row pixel scroll from a finger drag, 0 <= offset_px_ < row pitch.
  int offset_px_ = 0;

  // Height in pixels of each character.
  int char_height_;
};

// This class uses GRSurface's as the menu header and items.
class GraphicMenu : public Menu {
 public:
  // Constructs a Menu instance with the given |headers|, |items| and properties. Sets the initial
  // selection to |initial_selection|. |headers| and |items| will be made local copies.
  GraphicMenu(const GRSurface* graphic_headers, const std::vector<const GRSurface*>& graphic_items,
              size_t initial_selection, const DrawInterface& draw_funcs);
  virtual ~GraphicMenu();

  int Select(int sel) override;
  int SelectVisible(int sel) override {
    return Select(sel);
  }
  int Scroll(int updown __unused) override {
    return selection_;
  };
  int DrawHeader(int x, int y) const override;
  int DrawItems(int x, int y, int screen_width, bool long_press) const override;
  size_t ItemsCount() const override;
  bool IsMain() const override {
    return true;
  }
  void SetMenuHeight(int height __unused) override {}

  // Checks if all the header and items are valid GRSurface's; and that they can fit in the area
  // defined by |max_width| and |max_height|.
  static bool Validate(size_t max_width, size_t max_height, const GRSurface* graphic_headers,
                       const std::vector<const GRSurface*>& graphic_items);

  // Returns true if |surface| fits on the screen with a vertical offset |y|.
  static bool ValidateGraphicSurface(size_t max_width, size_t max_height, int y,
                                     const GRSurface* surface);

 private:
  // Menu headers and items in graphic icons. These are the copies owned by the class instance.
  std::unique_ptr<GRSurface> graphic_headers_;
  std::vector<std::unique_ptr<GRSurface>> graphic_items_;
};

class MenuDrawFunctions : public DrawInterface {
 public:
  MenuDrawFunctions(const DrawInterface& wrappee);
  void SetColor(UIElement e) const override {
    wrappee_.SetColor(e);
  }
  void DrawHighlightBar(int x, int y, int width, int height) const override {
    wrappee_.DrawHighlightBar(x, y, width, height);
  };
  void DrawScrollBar(int y, int height) const override {
    wrappee_.DrawScrollBar(y, height);
  }
  int DrawHorizontalRule(int y) const override {
    return wrappee_.DrawHorizontalRule(y);
  }
  void DrawSurface(const GRSurface* surface, int sx, int sy, int w, int h, int dx,
                   int dy) const override {
    wrappee_.DrawSurface(surface, sx, sy, w, h, dx, dy);
  }
  void DrawFill(int x, int y, int w, int h) const override {
    wrappee_.DrawFill(x, y, w, h);
  }
  void DrawTextIcon(int x, int y, const GRSurface* surface) const override {
    wrappee_.DrawTextIcon(x, y, surface);
  }
  int MenuCharHeight() const override {
    return wrappee_.MenuCharHeight();
  };
  int MenuCharWidth() const override {
    return wrappee_.MenuCharWidth();
  };
  int MenuItemPadding() const override {
    return wrappee_.MenuItemPadding();
  };
  int MenuItemSpacing() const override {
    return wrappee_.MenuItemSpacing();
  };
  int MenuItemHeight() const override {
    return wrappee_.MenuItemHeight();
  };
  bool DrawItemText(int x, int y, int w, int h, const std::string& item,
                    bool selected) const override {
    return wrappee_.DrawItemText(x, y, w, h, item, selected);
  }
  void RowsScroll(bool scrolls) const override { wrappee_.RowsScroll(scrolls); }
  int DrawTextLine(int x, int y, const std::string& line, bool bold) const override;
  int DrawTextLines(int x, int y, const std::vector<std::string>& lines) const override;
  int DrawWrappedTextLines(int x, int y, const std::vector<std::string>& lines) const override;

 private:
  const DrawInterface& wrappee_;
};

// Implementation of RecoveryUI appropriate for devices with a screen
// (shows an icon + a progress bar, text logging, menu, etc.)
// One drawn console row: a wrapped piece of a log line and how it is shown.
struct ConsoleRow {
  enum : uint8_t { kPlain, kNoise, kWarn, kError, kStep };
  std::string text;
  uint8_t kind = kPlain;
  bool first = true;  // first row of its log line; later rows are indented
  int repeat = 1;     // identical consecutive lines collapsed into this one
  int64_t source = -1;  // absolute start byte of the LOG line, shared by wrapped rows
};

class ScreenRecoveryUI : public RecoveryUI, public DrawInterface {
 public:
  ScreenRecoveryUI();
  ~ScreenRecoveryUI() override;

  bool Init(const std::string& locale) override;
  std::string GetLocale() const override;
  void WithDrawLock(const std::function<void()>& f) override {
    std::lock_guard<std::mutex> lg(updateMutex);
    f();
  }

  // overall recovery state ("background image")
  void SetBackground(Icon icon) override;
  void SetSystemUpdateText(bool security_update) override;

  // progress indicator
  void SetProgressType(ProgressType type) override;
  void ShowProgress(float portion, float seconds) override;
  void SetProgress(float fraction) override;

  void SetStage(int current, int max) override;

  // text log
  void ShowText(bool visible) override;
  bool IsTextVisible() override;
  bool WasTextEverVisible() override;

  // printing messages
  void Print(const char* fmt, ...) override __printflike(2, 3);
  void PrintOnScreenOnly(const char* fmt, ...) override __printflike(2, 3);
  void InstallStatus(const std::string& line) override;
  void InstallerPrint(const std::string& line) override;
  void ShowFile(const std::string& filename) override;

  // menu display
  size_t ShowMenu(const std::vector<std::string>& headers, const std::vector<std::string>& items,
                  size_t initial_selection, bool menu_only,
                  const std::function<int(int, bool)>& key_handler, bool refreshable) override;
  void SetTitle(const std::vector<std::string>& lines) override;

  void KeyLongPress(int) override;

  void Redraw();

  // Checks the background text image, for debugging purpose. It iterates the locales embedded in
  // the on-device resource files and shows the localized text, for manual inspection.
  void CheckBackgroundTextImages();

  // Displays the localized wipe data menu.
  size_t ShowPromptWipeDataMenu(const std::vector<std::string>& backup_headers,
                                const std::vector<std::string>& backup_items,
                                const std::function<int(int, bool)>& key_handler) override;

  // Displays the localized wipe data confirmation menu.
  size_t ShowPromptWipeDataConfirmationMenu(
      const std::vector<std::string>& backup_headers, const std::vector<std::string>& backup_items,
      const std::function<int(int, bool)>& key_handler) override;

  // For Lid switch handle
  int SetSwCallback(int code, int value) override;

  int MenuItemHeight() const override {
    return MenuCharHeight() + 2 * MenuItemPadding();
  }

  int MenuItemSpacing() const override {
    return 8;
  }

 protected:
  static constexpr int kMenuIndent = 24;

  // The margin that we don't want to use for showing texts (e.g. round screen, or screen with
  // rounded corners).
  const int margin_width_;
  const int margin_height_;

  // Number of frames per sec (default: 30) for both parts of the animation.
  const int animation_fps_;

  // The scale factor from dp to pixels. 1.0 for mdpi, 4.0 for xxxhdpi.
  const float density_;

  // Whether we should blank and unblank screen on init to workaround device specific issues
  bool blank_unblank_on_init_;

  virtual bool InitTextParams();

  virtual bool LoadWipeDataMenuText();

  // Creates a GraphicMenu with |graphic_header| and |graphic_items|. If the GraphicMenu isn't
  // valid or it doesn't fit on the screen; falls back to create a TextMenu instead. If succeeds,
  // returns a unique pointer to the created menu; otherwise returns nullptr.
  virtual std::unique_ptr<Menu> CreateMenu(const GRSurface* graphic_header,
                                           const std::vector<const GRSurface*>& graphic_items,
                                           const std::vector<std::string>& text_headers,
                                           const std::vector<std::string>& text_items,
                                           size_t initial_selection) const;

  // Creates a TextMenu with |text_headers| and |text_items|; and sets the menu selection to
  // |initial_selection|.
  virtual std::unique_ptr<Menu> CreateMenu(const std::vector<std::string>& text_headers,
                                           const std::vector<std::string>& text_items,
                                           size_t initial_selection) const;

  // Takes the ownership of |menu| and displays it.
  virtual size_t ShowMenu(std::unique_ptr<Menu>&& menu, bool menu_only,
                          const std::function<int(int, bool)>& key_handler,
                          bool refreshable = false);

  // Sets the menu highlight to the given index, wrapping if necessary. Returns the actual item
  // selected.
  virtual int SelectMenu(int sel);
  virtual int SelectMenu(const Point& point);
  virtual int ScrollMenu(int updown);

  // Returns the help message displayed on top of the menu.
  virtual std::vector<std::string> GetMenuHelpMessage() const;

  virtual void draw_background_locked();
  virtual void draw_battery_capacity_locked();
  virtual void draw_foreground_locked();
  virtual void draw_screen_locked();
  virtual void draw_menu_and_text_buffer_locked(const std::vector<std::string>& help_message);
  virtual void update_screen_locked();
  virtual void update_progress_locked();

  const GRSurface* GetCurrentFrame() const;
  const GRSurface* GetCurrentText() const;

  void BattMonitorThreadLoop();
  void ProgressThreadLoop();

  virtual void ShowFile(FILE*);
  void RecordStepLocked(const std::string& str);
  virtual void PrintV(const char*, bool, va_list);
  void PutChar(char);
  void ClearText();

  virtual void LoadAnimation();
  std::unique_ptr<GRSurface> LoadBitmap(const std::string& filename);
  std::unique_ptr<GRSurface> LoadLocalizedBitmap(const std::string& filename);

  int PixelsFromDp(int dp) const;
  virtual int GetAnimationBaseline() const;
  virtual int GetProgressBaseline() const;
  virtual int GetTextBaseline() const;

  // Returns pixel width of draw buffer.
  virtual int ScreenWidth() const;
  // Returns pixel height of draw buffer.
  virtual int ScreenHeight() const;

  // Implementation of the draw functions in DrawInterface.
  void SetColor(UIElement e) const override;
  void DrawHighlightBar(int x, int y, int width, int height) const override;
  void DrawScrollBar(int y, int height) const override;
  int DrawHorizontalRule(int y) const override;
  void DrawSurface(const GRSurface* surface, int sx, int sy, int w, int h, int dx,
                   int dy) const override;
  void DrawFill(int x, int y, int w, int h) const override;
  void DrawTextIcon(int x, int y, const GRSurface* surface) const override;
  int DrawTextLine(int x, int y, const std::string& line, bool bold) const override;
  // Installer and log output: always the built-in fixed font (never a theme
  // font), so ASCII art and aligned columns keep their grid.
  void DrawMonoLine(int x, int y, const std::string& line, bool bold) const;
  int mono_w_ = 18, mono_h_ = 32;
  int DrawTextLines(int x, int y, const std::vector<std::string>& lines) const override;
  int DrawWrappedTextLines(int x, int y, const std::vector<std::string>& lines) const override;
  int MenuCharHeight() const override {
    return menu_char_height_;
  }
  int MenuCharWidth() const override {
    return menu_char_width_;
  }
  int MenuItemPadding() const override {
    return menu_char_height_;
  }

  std::unique_ptr<MenuDrawFunctions> menu_draw_funcs_;

  // The layout to use.
  int layout_;

  // The images that contain localized texts.
  std::unique_ptr<GRSurface> erasing_text_;
  std::unique_ptr<GRSurface> error_text_;
  std::unique_ptr<GRSurface> installing_text_;
  std::unique_ptr<GRSurface> no_command_text_;

  // Localized text images for the wipe data menu.
  std::unique_ptr<GRSurface> cancel_wipe_data_text_;
  std::unique_ptr<GRSurface> factory_data_reset_text_;
  std::unique_ptr<GRSurface> try_again_text_;
  std::unique_ptr<GRSurface> wipe_data_confirmation_text_;
  std::unique_ptr<GRSurface> wipe_data_menu_header_text_;

  bool HasDashboard() const;
  void DrawDashboard();
  void DrawActivity();
  void DrawSampledActivity();
  bool Styled() const;
  void DrawStatusBar();
  void DrawPageHeader(bool back, bool back_selected);
  void DrawCard(int x, int y, int w, int h, int kind) const;
  void DrawBackdrop() const;
  void DrawInstallHero();
  struct Startup {
    int step = 3;  // 0 touch, 1 data, 2 mounts, 3 ready
    std::string label, detail;
    bool fresh = false;  // still within the startup window
  };
  Startup StartupState() const;
  mutable Startup startup_cache_;
  mutable double startup_next_ = 0;
  void DrawConsole();
  void DrawConsoleCard() const;
  std::string ConsoleBackgroundKey();
  std::unique_ptr<GRSurface> console_bg_;
  std::string console_bg_key_;
  int console_bg_uses_ = 0;
  bool motion_frame_ = false;
  double last_motion_t_ = 0;  // a drag or fling moved something; draw one frame
  void DrawMenuRow(int x, int y, int w, int h, const std::string& item, bool selected) const;
  bool DrawItemText(int x, int y, int w, int h, const std::string& item,
                    bool selected) const override;
  void RowsScroll(bool scrolls) const override { rows_scroll_ = scrolls; }
  mutable bool rows_scroll_ = false;
  void MenuText(int x, int y, const std::string& text, bool bold) const;
  struct Activity {
    std::string label, detail;
    int percent = 0, state = 0;  // state: 0 idle, 1 working, 2 done, 3 error
    bool show_percent = false, pulse = false, usb = false;
  };
  Activity ComputeActivity();
  bool ActivityChanged(const Activity& a) const;
  void DrawActivityLive();
  void DrawHeroRing(bool live = false);
  void DrawFish();
  template <typename Render> void DrawOwedFrame(Render render);
  void RefreshConsoleLive();
  bool DrawAnimationFrame(bool install_page);
  bool FishOn() const;
  bool anim_drew_ = false;  // the last animation frame changed pixels
  Activity activity_;
  custom::PanelArbiter arbiter_;  // who owns the Activity panel
  double anim_poll_at_ = 0;
  long drawn_minute_ = 0;
  long console_size_ = -1;
  int full_pending_ = 2;  // full redraws still owed to the other buffer
  int drawn_percent_ = -2, drawn_progress_type_ = -1;
  // ---- Themes (theme.h, theme_draw.inc).
  theme::Theme theme_;
  theme::Geometry geo_ = theme::HomeGeometry(theme::Theme{});
  theme::Rect act_rect_, live_bar_;
  theme::Activity act_style_ = theme::Activity::Card;
  bool act_home_ = false;
  struct Ring { int cx = 0, cy = 0, r = 0; } ring_;
  int hero_cx_ = 540, hero_cy_ = 1080, hero_r_ = 300;
  int theme_font_w_ = 0, theme_font_h_ = 0, console_cols_ = 0;
  std::vector<std::string> steps_;
  void TText(int x, int y, const std::string& s, bool bold) const;
  int TCW() const;
  int TCH() const;
  void TCenter(int cx, int y, const std::string& s, bool bold) const;
  void Patch(int l, int t, int r, int b, theme::Rgb fill) const;
  void DrawBackdropThemed(bool home) const;
  void DrawCardThemed(int x, int y, int w, int h, int kind) const;
  void DrawBackArrow(bool selected) const;
  void DrawPageHeaderThemed(bool back, bool back_selected);
  void DrawRowThemed(int x, int y, int w, int h, int kind) const;
  theme::Rgb RowGround(int kind) const;
  void DrawRowTextThemed(int x, int y, int w, int h, const std::string& item, bool selected) const;
  int DrawPageHeadings(int x, int y, const std::vector<std::string>& headers) const;
  static std::string PageNameOf(const std::vector<std::string>& headers);
  void DrawLogPanel(int x, int y, int w, int h) const;
  int LogPitch() const;
  void DrawLogRow(int x, int y, const std::string& row) const;
  std::string page_name_;
  std::vector<std::string> page_items_;
  void DrawSelection(const theme::Rect& r) const;
  void DrawHomeItem(int i, const theme::Rect& r, bool selected);
  void DrawConsoleButtonThemed(const theme::Rect& r) const;
  void DrawDashboardThemed();
  theme::Rgb ActBody() const;
  void DrawActivityThemed();
  void DrawRingLive();
  bool DrawDigits(int cx, int cy, const std::string& s) const;
  void DrawActivityLiveThemed();
  void DrawInstallThemed();
  void ReadConsole(int cols, int line_h);
  std::unique_ptr<GRSurface> home_img_, home_sel_img_, page_img_, title_img_;
  GRFont* theme_font_ = nullptr;
  // Optional big type (theme key big_font) for percentages and slab words.
  GRFont* big_font_ = nullptr;
  int big_font_w_ = 0, big_font_h_ = 0;
  std::vector<int> big_left_, big_adv_;
  int BigW(const std::string& s, int cell) const;
  int BigH(int cell) const;
  void BigT(int x, int y, const std::string& s, int cell, bool dots) const;
  // Background animation layer (theme key rain_font, theme_draw.inc DrawRain).
  GRFont* rain_font_ = nullptr;
  int rain_w_ = 0, rain_h_ = 0;
  int rain_seen_tick_ = -1, rain_owed_ = 0;
  mutable int rain_drawn_tick_ = -1;
  double rain_pause_until_ = 0;
  bool RainOn() const;
  int RainTick() const;
  void DrawRain();
  bool RainFrame(const unsigned char** px, int* stride) const;
  void RainGlyph(int x, int y, int glyph) const;
  void RainBlockText(std::vector<theme::Rect>*) const {}  // the phone's text is in the pixels
  // Optional mid-size display type (theme key mid_font) for slab lines and page names.
  GRFont* mid_font_ = nullptr;
  int mid_font_w_ = 0, mid_font_h_ = 0;
  std::vector<int> mid_left_, mid_adv_;
  int MidW(const std::string& s) const;
  // Host tests group glyph-by-glyph type into one text span; nothing on the phone.
  void TextRun(bool, int, int, int, int, const std::string&) const {}
  void MidT(int x, int y, const std::string& s) const;
  // Proportional body text (theme key body_font + its .metrics).
  int body_font_w_ = 0, body_font_h_ = 0;
  std::vector<int> body_left_[2], body_adv_[2];
  int BW(const std::string& s, bool bold = false) const;
  void BText(int x, int y, const std::string& s, bool bold) const;
  std::string BFit(const std::string& s, int px, int cw_unused = 0) const;
  GRFont* body_font_ = nullptr;
  // Optional page-name type (theme key name_font).
  GRFont* name_font_ = nullptr;
  int name_font_w_ = 0, name_font_h_ = 0;
  std::vector<int> name_left_, name_adv_;
  int NameW(const std::string& s) const;
  void NameT(int x, int y, const std::string& s) const;
  bool theme_budget_pending_ = false;
  bool LoadTheme(const std::string& id);
  bool LoadThemeFrom(const std::string& id, const std::string& dir);

 public:
  std::vector<std::pair<std::string, std::string>> ThemeList() override;
  bool ApplyTheme(const std::string& id, bool persist) override;
  std::string CurrentTheme() override;
  void ShowThemePicker() override;
  void ShowThemeList();

 protected:
  void ShowConsole(const std::string& path = "", bool refreshable = false);
  bool OnInstallInput(const InputEvent& evt) override;
  void SideloadWaiting(bool waiting) override;
  void BeginOperation(OperationKind kind, const std::string& name) override;
  void EndOperation(bool ok, const std::string& detail) override;
  // Nobody reads the input queue (the main thread installs): the input thread
  // opens and closes the console over the LOG page (install_console.h).
  bool InstallPageLocked() const;
  void EndCredential() override;
  void CommandInstallPreview(bool enabled) override;
  bool pending_sideload_ = false;
  void EnterSideloadWaitingLocked();
  bool command_preview_ = false;
  bool OnTouchPath(const Point& raw, int phase) override;
  bool AskCredential(int kind, const std::string& title, const std::string& message,
                     const std::string& error, int attempts, std::string* out) override;
  void TimedFlip();
  void DescribeModal(lab_ui::Page& page);
  void DescribePicker(lab_ui::Page& page);
  void DescribeConsole(lab_ui::Page& page);
  void DescribeHome(lab_ui::Page& page);
  void DescribeMenu(lab_ui::Page& page);
  void DrawCredential();
  // Theme picker gallery and preview (picker.inc, theme_picker.h).
  using GRSurfaceT = GRSurface;
  theme_picker::State* picker_ = nullptr;  // open while set; owned by ShowThemePicker
  std::unique_ptr<Menu> picker_home_;      // home items: the preview draws the theme's home
  bool picker_preview_ = false;            // DrawActivity gives way to the bar
  double picker_fling_v_ = 0, picker_fling_px_ = 0;
  shot_request::Poll shot_poll_;  // progress thread: serve a waiting screenshot request
  std::map<std::string, std::unique_ptr<GRSurface>> thumbs_;  // decoded once per theme
  GRSurfaceT* PickerThumb(const std::string& id);
  std::vector<int> text_left_, text_adv_;
  int PropW(const std::string& s) const;
  void PropT(int x, int y, const std::string& s, bool bold) const;
  std::string PropFit(const std::string& s, int px) const;
  void DrawThemePicker();
  void DrawPickerThumb(const theme_picker::State& s, size_t i);
  void DrawPickerBar();
  theme::Rect t_home_activity() const;
  bool cred_open_ = false;
  credential::Pad cred_pad_;
  std::string cred_title_, cred_msg_, cred_err_;
  int cred_attempts_ = 0;
  bool OnDrag(int dy, bool release, double velocity) override;
  void StepFling(double t);
  bool console_open_ = false;
  bool install_console_ = false;  // opened over the install page (OnInstallInput)
  double console_px_ = 0;     // scrolled back from the newest line, in pixels
  bool drag_dirty_ = false;   // the console moved and waits for the next frame
  double fling_v_ = 0, menu_fling_v_ = 0, menu_fling_px_ = 0, fling_t_ = 0;
  std::string console_title_ = "CONSOLE";
  int console_scroll_ = 0, console_rows_ = 1;
  double console_read_at_ = 0;
  std::vector<ConsoleRow> console_lines_;
  // The install's own output, owned by the install: cleared by
  // BeginOperation(kInstall), fed only by InstallerPrint, frozen by
  // EndOperation. The install console shows this and nothing else.
  std::vector<std::string> installer_out_;
  unsigned long installer_gen_ = 0, console_gen_ = 0;
  int console_line_h_ = 36;
  int console_pill_x_ = 0, console_pill_y_ = 0, console_pill_w_ = 0, console_pill_h_ = 0;
  std::string console_log_ = "/tmp/recovery.log";
  std::string sys_root_;
  // Directory of the harness and adb push progress files (host tests: a private one).
  std::string tmp_dir_ = "/tmp";
  mutable UIElement last_color_ = UIElement::MENU;
  std::unique_ptr<GRSurface> tiles_, fish_, title_;
  std::unique_ptr<GRSurface> lineage_logo_;
  std::unique_ptr<GRSurface> back_icon_;
  std::unique_ptr<GRSurface> back_icon_sel_;
  std::unique_ptr<GRSurface> fastbootd_logo_;

  // current_icon_ points to one of the frames in intro_frames_ or loop_frames_, indexed by
  // current_frame_, or error_icon_.
  Icon current_icon_;
  std::unique_ptr<GRSurface> error_icon_;
  std::vector<std::unique_ptr<GRSurface>> intro_frames_;
  std::vector<std::unique_ptr<GRSurface>> loop_frames_;
  size_t current_frame_;
  bool intro_done_;

  // progress_bar and stage_marker images.
  std::unique_ptr<GRSurface> progress_bar_empty_;
  std::unique_ptr<GRSurface> progress_bar_fill_;
  std::unique_ptr<GRSurface> stage_marker_empty_;
  std::unique_ptr<GRSurface> stage_marker_fill_;

  ProgressType progressBarType;
  std::string sideload_path_ = "/tmp/sideload.progress";  // sideload_status::Path()
  void FeedOperationProgress();
  operation::Machine op_;  // the running install or wipe: the Activity panel renders it (operation.h)
  std::string first_error_;  // first error line printed since the install started
  std::string last_step_;  // newest printed line, shown in the Activity panel

  float progressScopeStart, progressScopeSize, progress;
  double progressScopeTime, progressScopeDuration;

  // true when both graphics pages are the same (except for the progress bar).
  bool pagesIdentical;

  size_t text_cols_, text_rows_;
  // Columns new log text wraps at: text_cols_, less for a wider theme font.
  size_t wrap_cols_ = 0;
  size_t WrapCols() const { return wrap_cols_ ? wrap_cols_ : text_cols_; }

  // Log text overlay, displayed when a magic key is pressed.
  char** text_;
  size_t text_col_, text_row_;

  bool show_text;
  bool show_text_ever;  // has show_text ever been true?

  std::vector<std::string> title_lines_;

  std::unique_ptr<Menu> menu_;
  // The page just left stays on screen until the next one is complete (page_hold.h).
  page_hold::PageHold<Menu> page_hold_;
  int menu_start_y_;

  // An alternate text screen, swapped with 'text_' when we're viewing a log file.
  char** file_viewer_text_;

  std::thread progress_thread_;
  std::atomic<bool> progress_thread_stopped_{ false };

  int stage, max_stage;

  int char_width_;
  int char_height_;
  int menu_char_height_;
  int menu_char_width_;

  // The locale that's used to show the rendered texts.
  bool locale_preview_ = false;  // protected by updateMutex
  std::string locale_;
  bool rtl_locale_;

  std::mutex updateMutex;

  std::thread batt_monitor_thread_;
  std::atomic<bool> batt_monitor_thread_stopped_{ false };
  int32_t batt_capacity_;
  bool charging_;

  // Switch the display to active one after graphics is ready
  bool is_graphics_available;

  bool is_battery_less;

 private:
  void SetLocale(const std::string&);

  // Display the background texts for "erasing", "error", "no_command" and "installing" for the
  // selected locale.
  void SelectAndShowBackgroundText(const std::vector<std::string>& locales_entries, size_t sel);

};

// Themes for a settings page, acting on the running ScreenRecoveryUI: theme
// ids ("default" first), apply and keep one for the next boot, the active id.
std::vector<std::string> ThemeList();
bool ApplyTheme(const std::string& id);
std::string CurrentTheme();

#endif  // RECOVERY_UI_H
