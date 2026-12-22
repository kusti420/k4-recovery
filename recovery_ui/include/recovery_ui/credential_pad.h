#pragma once
// The screen lock prompt that unlocks /data: PIN pad, password keyboard or
// 3 x 3 pattern grid on the 1080 x 2400 page. Layout, hit testing, key focus
// and editing only; screen_ui.cpp draws it and feeds it touches and keys.
// Shared by the host tests (tests/custom/credential.cpp).
#include <string>
#include <vector>

#include "../../theme.h"

namespace credential {

enum class Kind { kPin, kPassword, kPattern };

// Key actions; a printable character is its own code (> 0).
enum Action : int { kDel = -1, kOk = -2, kSkip = -3, kShift = -4, kSym = -5, kClear = -6, kDot0 = -100 };

struct Key {
  theme::Rect r;
  std::string label;
  int action;
};

// Page frame: content between the header and the Activity panel (1970).
constexpr int kTitleY = 440, kMessageY = 520, kFieldY = 600, kFieldH = 130, kErrorY = 760;
constexpr int kPadTop = 840, kSkipY = 1800, kSkipH = 130;
constexpr int kPatternTop = 940, kPatternStep = 270, kDotHit = 110;

enum class Result { kNone, kSubmit, kSkip };

struct Pad {
  Kind kind = Kind::kPin;
  bool shift = false, sym = false;
  std::string entry;          // typed text, or the pattern as digits '1'..'9'
  int focus = 0;              // key under keyboard focus (volume keys / arrows)

  std::vector<Key> Keys() const {
    std::vector<Key> keys;
    auto add = [&](int x, int y, int w, int h, std::string label, int action) {
      keys.push_back({ { x, y, w, h }, std::move(label), action });
    };
    if (kind == Kind::kPin) {
      const char* labels[] = { "1", "2", "3", "4", "5", "6", "7", "8", "9" };
      constexpr int w = 300, h = 200, gap = 30, left = (1080 - 3 * w - 2 * gap) / 2;
      for (int i = 0; i < 9; ++i)
        add(left + (i % 3) * (w + gap), kPadTop + (i / 3) * (h + gap), w, h, labels[i], labels[i][0]);
      const int y = kPadTop + 3 * (h + gap);
      add(left, y, w, h, "DEL", kDel);
      add(left + w + gap, y, w, h, "0", '0');
      add(left + 2 * (w + gap), y, w, h, "OK", kOk);
    } else if (kind == Kind::kPassword) {
      static const char* lower[] = { "1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm" };
      static const char* upper[] = { "1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM" };
      static const char* syms[] = { "!@#$%^&*()", "-_=+[]{}\\|", ";:'\",.<>/?", "`~" };
      const char* const* rows = sym ? syms : shift ? upper : lower;
      constexpr int w = 96, h = 160, gap = 8, pitch = w + gap;
      for (int row = 0; row < 4; ++row) {
        const std::string chars = rows[row];
        const int n = static_cast<int>(chars.size());
        const int left = (1080 - (n * pitch - gap)) / 2;
        for (int i = 0; i < n; ++i)
          add(left + i * pitch, kPadTop + row * (h + gap), w, h, std::string(1, chars[i]), chars[i]);
      }
      const int y = kPadTop + 4 * (h + gap);
      add(28, y, 200, h, sym ? "abc" : "?123", kSym);
      add(236, y, 200, h, shift ? "SHIFT*" : "SHIFT", kShift);
      add(444, y, 232, h, "space", ' ');
      add(684, y, 180, h, "DEL", kDel);
      add(872, y, 180, h, "OK", kOk);
    } else {
      for (int i = 0; i < 9; ++i) {
        const int cx = 540 + (i % 3 - 1) * kPatternStep, cy = kPatternTop + (i / 3) * kPatternStep;
        add(cx - kDotHit, cy - kDotHit, 2 * kDotHit, 2 * kDotHit, "", kDot0 - i);
      }
      const int y = kPatternTop + 2 * kPatternStep + 150;
      add(90, y, 430, 150, "CLEAR", kClear);
      add(560, y, 430, 150, "OK", kOk);
    }
    add(90, kSkipY, 900, kSkipH, "Skip (leave data locked)", kSkip);
    return keys;
  }

  int Hit(int x, int y) const {
    const auto keys = Keys();
    for (size_t i = 0; i < keys.size(); ++i)
      if (keys[i].r.in(x, y)) return static_cast<int>(i);
    return -1;
  }

  // A finger drawing the pattern at (x, y): |start| on touch-down begins a new
  // pattern. Returns true when the point is on a dot (that dot is added once).
  bool Trace(int x, int y, bool start) {
    if (kind != Kind::kPattern) return false;
    const int i = Hit(x, y);
    const auto keys = Keys();
    if (i < 0 || keys[i].action > kDot0 || keys[i].action <= kDot0 - 9) return false;
    if (start) entry.clear();
    const int keep = focus;
    Press(i);
    focus = keep;
    return true;
  }

  // Index of the OK key (focus target when a drawn pattern is submitted).
  int OkIndex() const {
    const auto keys = Keys();
    for (size_t i = 0; i < keys.size(); ++i)
      if (keys[i].action == kOk) return static_cast<int>(i);
    return -1;
  }

  void MoveFocus(int delta) {
    const int n = static_cast<int>(Keys().size());
    focus = ((focus + delta) % n + n) % n;
  }

  bool Ready() const {
    if (kind == Kind::kPattern) {
      if (entry.size() < 4) return false;
      bool seen[9] = {};
      for (char c : entry) {
        if (c < '1' || c > '9' || seen[c - '1']) return false;
        seen[c - '1'] = true;
      }
      return true;
    }
    return kind == Kind::kPin ? entry.size() >= 4 : !entry.empty();
  }

  Result Press(int index) {
    const auto keys = Keys();
    if (index < 0 || index >= static_cast<int>(keys.size())) return Result::kNone;
    focus = index;
    const int a = keys[index].action;
    if (a == kSkip) return Result::kSkip;
    if (a == kOk) return Ready() ? Result::kSubmit : Result::kNone;
    if (a == kDel) {
      if (!entry.empty()) entry.pop_back();
    } else if (a == kClear) {
      entry.clear();
    } else if (a == kShift) {
      shift = !shift;
      sym = false;
    } else if (a == kSym) {
      sym = !sym;
    } else if (a <= kDot0 && a > kDot0 - 9) {
      const char c = static_cast<char>('1' + (kDot0 - a));
      if (entry.find(c) == std::string::npos && entry.size() < 9) {
        // As on the lock screen: a line over an unused dot takes that dot too.
        if (!entry.empty()) {
          const int a0 = entry.back() - '1', b0 = c - '1';
          const int dr = b0 / 3 - a0 / 3, dc = b0 % 3 - a0 % 3;
          const char mid = static_cast<char>('1' + (a0 / 3 + dr / 2) * 3 + a0 % 3 + dc / 2);
          if (dr % 2 == 0 && dc % 2 == 0 && entry.find(mid) == std::string::npos) entry += mid;
        }
        entry += c;
      }
    } else if (a > 0 && entry.size() < 64) {
      entry += static_cast<char>(a);
      if (shift && kind == Kind::kPassword) shift = false;  // one capital, like a phone keyboard
    }
    return Result::kNone;
  }

  // What the entry field shows: never the secret itself.
  std::string Masked() const {
    if (kind == Kind::kPattern) return entry.empty() ? "Tap the dots in order" : std::to_string(entry.size()) + " dots";
    return std::string(entry.size(), '*');
  }

  void Wipe() {
    for (auto& c : entry) c = '\0';
    entry.clear();
  }
};

inline const char* Noun(Kind k) {
  return k == Kind::kPin ? "PIN" : k == Kind::kPassword ? "password" : "pattern";
}

}  // namespace credential
