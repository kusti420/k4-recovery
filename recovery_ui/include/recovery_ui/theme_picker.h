#pragma once
// Rows of the one theme picker (Settings -> Theme): a Cancel row on top so a
// key-only user can leave without keeping a preview, and the saved theme marked.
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

}  // namespace theme_picker
