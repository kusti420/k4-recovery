#pragma once
// The one theme picker (Settings -> Theme). Styled screens show a gallery:
// a 2-column grid of thumbnails (themes/<id>/thumb.png, baked by
// tools/themes/build.py), a tap opens a full-screen live preview with an
// Apply / Cancel bar. Keys: volume moves (and switches theme while
// previewing), power opens the preview or applies, holding power (Back)
// cancels. Pure: layout, hit tests and the key/touch state machine, so the
// host tests drive exactly what the phone runs.
// The stock (unstyled) screen keeps the text list: Rows() and SavedRow().
#include <linux/input.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace theme_picker {

constexpr const char* kCancelRow = "Cancel (keep the saved theme)";

// |list| is ThemeList(): (id, display name).
inline std::vector<std::string> Rows(const std::vector<std::pair<std::string, std::string>>& list,
                                     const std::string& saved) {
  std::vector<std::string> rows{kCancelRow};
  for (const auto& t : list) rows.push_back(t.first == saved ? t.second + " (saved)" : t.second);
  return rows;
}

// Row of the saved theme (the first selection), or the Cancel row.
inline size_t SavedRow(const std::vector<std::pair<std::string, std::string>>& list, const std::string& saved) {
  for (size_t i = 0; i < list.size(); ++i)
    if (list[i].first == saved) return i + 1;
  return 0;
}

// ---- Gallery layout (1080x2400). Thumbnails are 1/3 of the screen.
constexpr int kThumbW = 360, kThumbH = 800, kRadius = 28;
constexpr int kCol[2] = { 136, 584 };       // 136 | 360 | 88 | 360 | 136
constexpr int kNameGap = 24, kNameH = 64;   // name line under each thumbnail
constexpr int kPitch = kThumbH + kNameGap + kNameH + 56;
constexpr int kTop = 520;                   // under the page header and the hint line
constexpr int kHintY = 436;                 // "Tap a theme to preview it."
// Preview: the theme's home down to its Activity panel, then one strip:
// name and position, Cancel left, Apply right, clear of the rounded corners.
constexpr int kPanelY = 2060, kCaptionY = 2076, kBarY = 2148, kBarH = 136;
struct Box { int x, y, w, h; bool in(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; } };
constexpr Box kCancelBtn{ 48, kBarY, 476, kBarH }, kApplyBtn{ 556, kBarY, 476, kBarH };
// Tiles fade out over this many px above the view's bottom edge.
constexpr int kFade = 40;
// Bottom of the grid view: well above the key hint line (hint_top - 40).
inline int ViewBottom(int key_hint_top) { return key_hint_top - 40; }

struct Entry { std::string id, name; };

enum class Mode { Grid, Preview };

struct Action {
  enum Kind { None, Redraw, Preview, Restore, Apply, Leave } kind = None;
  size_t index = 0;  // Preview / Apply: the theme
};

struct State {
  std::vector<Entry> themes;
  size_t saved = 0;     // index of the saved theme (the badge)
  size_t focus = 0;     // key focus in the grid
  size_t shown = 0;     // previewed theme in Preview mode
  Mode mode = Mode::Grid;
  int scroll = 0;       // px the grid is scrolled down
  int view_bottom = 1880;

  int ViewH() const { return view_bottom - kTop; }
  int Rows() const { return static_cast<int>((themes.size() + 1) / 2); }
  // 16 px above the first row and below the last: room for the focus ring.
  int ContentH() const { return Rows() ? Rows() * kPitch - 56 + 32 + kFade : 0; }
  int MaxScroll() const { return std::max(0, ContentH() - ViewH()); }
  // Top-left of a thumbnail on screen (may be outside the view).
  Box Thumb(size_t i) const {
    return { kCol[i % 2], kTop + 16 - scroll + static_cast<int>(i / 2) * kPitch, kThumbW, kThumbH };
  }
  void Clamp() { scroll = std::clamp(scroll, 0, MaxScroll()); }
  void Reveal(size_t i) {
    const int top = static_cast<int>(i / 2) * kPitch, bottom = top + 32 + kThumbH + kNameGap + kNameH + kFade;
    if (top < scroll) scroll = top;
    if (bottom > scroll + ViewH()) scroll = bottom - ViewH();
    Clamp();
  }
};

inline State Make(const std::vector<std::pair<std::string, std::string>>& list, const std::string& saved,
                  int view_bottom) {
  State s;
  for (const auto& t : list) {
    std::string name = t.second;
    // "Default (Recovery)" in lists; the gallery's caption is short.
    if (const size_t p = name.find(" ("); t.first == "default" && p != std::string::npos) name.resize(p);
    s.themes.push_back({ t.first, name });
  }
  for (size_t i = 0; i < s.themes.size(); ++i)
    if (s.themes[i].id == saved) s.saved = i;
  s.focus = s.shown = s.saved;
  s.view_bottom = view_bottom;
  s.Reveal(s.focus);
  return s;
}

// Thumbnail under a touch, or -1.
inline int Hit(const State& s, int x, int y) {
  if (y < kTop || y >= s.view_bottom) return -1;
  for (size_t i = 0; i < s.themes.size(); ++i) {
    const Box b = s.Thumb(i);
    if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h + kNameGap + kNameH) return static_cast<int>(i);
  }
  return -1;
}

// A key. |back| is KEY_BACK (holding power on the A52s, key_nav.h).
inline Action OnKey(State& s, int key) {
  const size_t n = s.themes.size();
  if (!n) return { Action::Leave };
  const bool prev = key == KEY_VOLUMEUP || key == KEY_UP || key == KEY_LEFT;
  const bool next = key == KEY_VOLUMEDOWN || key == KEY_DOWN || key == KEY_RIGHT;
  const bool ok = key == KEY_POWER || key == KEY_ENTER;
  const bool back = key == KEY_BACK || key == KEY_BACKSPACE || key == KEY_ESC;
  if (s.mode == Mode::Preview) {
    if (ok) return { Action::Apply, s.shown };
    if (back) {
      s.mode = Mode::Grid;
      s.focus = s.shown;
      s.Reveal(s.focus);
      return { Action::Restore };
    }
    if ((prev && s.shown > 0) || (next && s.shown + 1 < n)) {
      s.shown = prev ? s.shown - 1 : s.shown + 1;
      return { Action::Preview, s.shown };
    }
    return {};
  }
  if (ok) {
    s.mode = Mode::Preview;
    s.shown = s.focus;
    return { Action::Preview, s.shown };
  }
  if (back) return { Action::Leave };
  // Arrow keys on a keyboard move by rows; volume steps through the themes.
  const size_t step = key == KEY_UP || key == KEY_DOWN ? 2 : 1;
  if (prev && s.focus >= step) s.focus -= step;
  else if (next && s.focus + step < n) s.focus += step;
  else if (key == KEY_PAGEUP || key == KEY_SCROLLUP) s.scroll -= kPitch / 2, s.Clamp();
  else if (key == KEY_PAGEDOWN || key == KEY_SCROLLDOWN) s.scroll += kPitch / 2, s.Clamp();
  else return {};
  if (prev || next) s.Reveal(s.focus);
  return { Action::Redraw };
}

// A tap. |back_arrow|: the tap hit the page's back arrow.
inline Action OnTap(State& s, int x, int y, bool back_arrow) {
  if (s.mode == Mode::Preview) {
    if (kApplyBtn.in(x, y)) return { Action::Apply, s.shown };
    if (kCancelBtn.in(x, y)) {
      s.mode = Mode::Grid;
      s.focus = s.shown;
      s.Reveal(s.focus);
      return { Action::Restore };
    }
    return {};
  }
  if (back_arrow) return { Action::Leave };
  const int i = Hit(s, x, y);
  if (i < 0) return {};
  s.focus = s.shown = static_cast<size_t>(i);
  s.mode = Mode::Preview;
  return { Action::Preview, s.shown };
}

// A finger drag in the grid: the content follows the finger.
inline bool OnDrag(State& s, int dy) {
  if (s.mode != Mode::Grid) return false;
  const int before = s.scroll;
  s.scroll -= dy;
  s.Clamp();
  return s.scroll != before;
}

}  // namespace theme_picker
