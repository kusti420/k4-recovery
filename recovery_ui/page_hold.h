#pragma once
// Page switches without popping. Between two menus the recovery keeps running:
// the progress thread redraws at 24 fps, SetBackground/SetProgressType/Print
// redraw, and stock code dropped menu_ the moment ShowMenu returned. Every such
// frame showed the bare text/log page for a moment ("things pop in and out").
//
// PageHold keeps the page that was just left on screen until the next page is
// installed (one complete frame, one flip) or something explicitly needs the
// log view (ShowFile, ShowText). It also remembers the selection of normal
// (non menu_only) menus, so going back lands on the row the user left.
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace page_hold {

inline std::string Signature(const std::vector<std::string>& headers, const std::vector<std::string>& items) {
  std::string s;
  for (auto* v : { &headers, &items }) {
    for (auto& x : *v) s += x + '\x1f';
    s += '\x1e';
  }
  return s;
}

template <typename MenuT>
class PageHold {
 public:
  // ShowMenu returned: keep drawing |menu| until something replaces it.
  void Leave(std::unique_ptr<MenuT>* menu) { held_ = std::move(*menu); }
  // Explicit log view or graphics page: the held page goes away.
  void Release() { held_.reset(); }
  bool held() const { return held_ != nullptr || drawing_held_; }
  // Swap the held page in while drawing; |menu| is the live menu_ slot.
  struct Draw {
    Draw(PageHold& h, std::unique_ptr<MenuT>* menu) : h_(h), menu_(menu) {
      if (!*menu_ && h_.held_) {
        *menu_ = std::move(h_.held_);
        h_.drawing_held_ = swapped_ = true;
      }
    }
    ~Draw() {
      if (swapped_) {
        h_.held_ = std::move(*menu_);
        h_.drawing_held_ = false;
      }
    }
    PageHold& h_;
    std::unique_ptr<MenuT>* menu_;
    bool swapped_ = false;
  };

  // Selection memory for menus the user navigates through (not confirmations).
  void Remember(const std::string& sig, int selection) {
    if (selection >= 0) selection_[sig] = selection;
  }
  void Forget(const std::string& sig) { selection_.erase(sig); }
  int Recall(const std::string& sig, int fallback) const {
    auto it = selection_.find(sig);
    return it == selection_.end() ? fallback : it->second;
  }

 private:
  bool drawing_held_ = false;
  std::unique_ptr<MenuT> held_;
  std::map<std::string, int> selection_;
};

}  // namespace page_hold
