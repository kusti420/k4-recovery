#pragma once
// A visible attribute that changes back and forth is a flicker, whatever drives
// it (owner, 2026-12-19: the Activity slab went white/orange/white at the end of
// an install while every frame-level check was green). Feed every visible
// attribute of every element over a timeline (simulated clock); the check flags
//  - A->B->A: a value comes back to the one it left within kBack seconds;
//  - more than kRate changes inside any one second (categorical attributes);
//  - for numbers (percent): a drop that rises back to the old value within kBack
//    (a new operation starting from 0 and staying there is not a hit).
// Detail text (the installer's step line) changes several times a second at the
// end of an install by design: it is checked for A->B->A only (Kind::kText).
#include <cstdio>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace oscillation {

enum class Kind { kState, kText, kNumber };
constexpr double kBack = 3.0, kRate = 2;

struct Hit {
  std::string key, what;
  double t;
};

class Check {
 public:
  std::string last_family;  // FeedActivity: the operation shown on the last sample
  // key: "element.attribute"; value: what is visible. Call on every sample.
  void Feed(const std::string& key, const std::string& value, double t, Kind kind = Kind::kState) {
    auto& h = hist_[key];
    if (!h.seen) { h.seen = true; h.cur = value; return; }
    if (value == h.cur) return;
    if (kind == Kind::kNumber) {
      const long v = std::stol(value), c = std::stol(h.cur);
      if (v < c) h.drops.push_back({ t, c, value });
      // A drop that rose back to (or past) the level it fell from.
      for (auto it = h.drops.begin(); it != h.drops.end();) {
        if (t - it->t > kBack) { it = h.drops.erase(it); continue; }
        if (v >= it->from && v > c) {
          Add(key, std::to_string(it->from) + " -> " + it->to + " -> " + value, t, it->t);
          it = h.drops.erase(it);
          continue;
        }
        ++it;
      }
      h.cur = value;
      return;
    }
    // A->B->A: back to the value before the last change, soon after that change.
    if (h.has_prev && value == h.prev && t - h.changed <= kBack)
      Add(key, Q(h.prev) + " -> " + Q(h.cur) + " -> " + Q(value) + " in " + Ms(t - h.changed), t, h.changed);
    if (kind == Kind::kState) {
      h.times.push_back(t);
      while (!h.times.empty() && t - h.times.front() > 1.0) h.times.pop_front();
      if (h.times.size() > kRate && t - h.last_rate > 1.0) {
        Add(key, std::to_string(h.times.size()) + " changes in 1 s (now " + Q(value) + ")", t, h.times.front());
        h.last_rate = t;
      }
    }
    h.prev = h.cur, h.has_prev = true, h.changed = t, h.cur = value;
  }
  // Drops the history of every key starting with |prefix| (a new operation starts).
  void Forget(const std::string& prefix) {
    for (auto it = hist_.lower_bound(prefix); it != hist_.end() && it->first.rfind(prefix, 0) == 0;) it = hist_.erase(it);
  }
  const std::vector<Hit>& hits() const { return hits_; }
  // Prints the hits (at most `max`) prefixed with `where`; returns their count.
  size_t Report(const std::string& where, size_t max = 6) const {
    for (size_t i = 0; i < hits_.size() && i < max; ++i)
      fprintf(stderr, "OSCILLATION %s %s at %.2f s: %s\n", where.c_str(), hits_[i].key.c_str(), hits_[i].t,
              hits_[i].what.c_str());
    if (hits_.size() > max) fprintf(stderr, "OSCILLATION %s ... %zu more\n", where.c_str(), hits_.size() - max);
    return hits_.size();
  }

 private:
  struct Drop { double t; long from; std::string to; };
  struct History {
    bool seen = false, has_prev = false;
    std::string cur, prev;
    double changed = -1e9, last_rate = -1e9;
    std::deque<double> times;
    std::vector<Drop> drops;
  };
  static std::string Q(const std::string& s) { return "\"" + s + "\""; }
  static std::string Ms(double d) { char b[32]; snprintf(b, sizeof(b), "%.0f ms", d * 1000); return b; }
  void Add(const std::string& key, const std::string& what, double t, double) { hits_.push_back({ key, what, t }); }
  std::map<std::string, History> hist_;
  std::vector<Hit> hits_;
};

// Which operation the panel shows, from what it shows: an A->B->A across two
// different operations (a wipe, then a push) is two things happening, not a
// flicker; inside one operation it is.
template <class Activity>
std::string Family(const Activity& a) {
  if (a.state == 3) return "error";
  if (a.label.rfind("Push", 0) == 0 || a.label.rfind("ADB push", 0) == 0) return "push";
  if (a.label.rfind("Receiving", 0) == 0 || a.label.rfind("Waiting for adb", 0) == 0) return "sideload";
  if (a.state == 0 || a.label == "Ready") return "rest";
  return "task";
}

// Every visible attribute of the Activity panel, keyed by the operation shown.
template <class Activity>
std::string FeedActivity(Check& c, const Activity& a, double t) {
  // Each run of one operation is its own history: a sideload waiting again
  // after an install is a new run, not the old one flipping back.
  const std::string el = "activity[" + Family(a) + "].";
  if (c.last_family != Family(a)) c.Forget(el), c.last_family = Family(a);
  c.Feed(el + "state", std::to_string(a.state), t);
  c.Feed(el + "label", a.label, t);
  c.Feed(el + "show_percent", a.show_percent ? "1" : "0", t);
  c.Feed(el + "pulse", a.pulse ? "1" : "0", t);
  c.Feed(el + "detail", a.detail, t, Kind::kText);
  if (a.show_percent) c.Feed(el + "percent", std::to_string(a.percent), t, Kind::kNumber);
  return el;
}

}  // namespace oscillation
