#pragma once
#include <algorithm>
#include <string>

namespace text_utf8 {
inline bool Continuation(unsigned char c) { return (c & 0xc0) == 0x80; }

// Keep existing byte budgets. Move both cuts toward the omitted middle's
// outside so a multi-byte code point never straddles the ellipsis.
inline std::string Head(const std::string& s, size_t count) {
  count = std::min(count, s.size());
  while (count && count < s.size() && Continuation(s[count])) --count;
  return s.substr(0, count);
}

inline std::string Tail(const std::string& s, size_t count) {
  size_t start = s.size() - std::min(count, s.size());
  while (start < s.size() && Continuation(s[start])) ++start;
  return s.substr(start);
}

// Directory entries need not be UTF-8. Replace each malformed byte in the
// exported label only, never in the underlying filesystem path.
inline std::string Clean(std::string s) {
  for (size_t i = 0; i < s.size();) {
    const unsigned char c = s[i];
    if (c < 0x80) {
      ++i;
      continue;
    }
    const size_t n = c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
    bool ok = c >= 0xc2 && c <= 0xf4 && n <= s.size() - i;
    for (size_t j = 1; ok && j < n; ++j) ok = Continuation(s[i + j]);
    if (ok) {
      const unsigned char b = s[i + 1];
      // Reject overlong forms, surrogates and values beyond U+10FFFF.
      ok = !(c == 0xe0 && b < 0xa0) && !(c == 0xed && b >= 0xa0) &&
           !(c == 0xf0 && b < 0x90) && !(c == 0xf4 && b >= 0x90);
    }
    if (ok) i += n;
    else s[i++] = '?';
  }
  return s;
}
}  // namespace text_utf8
