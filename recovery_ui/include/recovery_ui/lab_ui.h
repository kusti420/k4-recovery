#pragma once
#include <string>
#include <vector>
#include "text_utf8.h"

// Snapshot of the touch targets of a single frame.
namespace lab_ui {
struct Control {
  std::string id, label;
  int x, y, w, h;
  bool selected, enabled;
};

inline std::string Quote(const std::string& value) {
  constexpr char hex[] = "0123456789abcdef";
  std::string out = "\"";
  for (unsigned char c : text_utf8::Clean(value)) {
    if (c < 32) {
      out += "\\u00";
      out += hex[c >> 4];
      out += hex[c & 15];
    } else {
      if (c == '"' || c == '\\') out += '\\';
      out += c;
    }
  }
  return out + '"';
}

struct Page {
  std::string title;
  std::vector<Control> controls;
  bool more_above = false, more_below = false;
  void Add(const std::string& id, const std::string& label, int x, int y, int w, int h,
           bool selected, bool enabled) {
    controls.push_back({id, label, x, y, w, h, selected, enabled});
  }
  std::string Json() const {
    auto bit = [](bool b) { return b ? "true" : "false"; };
    std::string out = "{\"title\":" + Quote(title) + ",\"more_above\":" + bit(more_above) +
                      ",\"more_below\":" + bit(more_below) + ",\"controls\":[";
    bool first = true;
    for (const auto& c : controls) {
      if (!first) out += ',';
      first = false;
      out += "{\"id\":" + Quote(c.id) + ",\"label\":" + Quote(c.label) +
             ",\"x\":" + std::to_string(c.x) + ",\"y\":" + std::to_string(c.y) +
             ",\"w\":" + std::to_string(c.w) + ",\"h\":" + std::to_string(c.h) +
             ",\"selected\":" + bit(c.selected) + ",\"enabled\":" + bit(c.enabled) + "}";
    }
    return out + "]}\n";
  }
};
}  // namespace lab_ui
