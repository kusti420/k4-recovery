#pragma once
// One operation state machine for the Activity panel (owner, 2026-12-19: the
// bottom slab flipped white and orange at the end of an install). The panel
// used to re-derive its state every frame from independent sources and guess
// ("percent >= 100 means Done"): the installer opens a new progress scope
// after one reached 1.0, so Done came and went. Now the code that knows feeds
// explicit lifecycle events, the machine only moves forward, and the panel
// renders the machine:
//   Begin (install.cpp, the wipes) -> Running -> End(result) -> Done | Failed
//   -> after the hold, Idle. A new Begin starts the next operation.
// Progress shown is monotonic within an operation and stays under 100 until
// the result; Step and Progress outside Running, a second Begin while
// Running and an End without Running are rejected.
#include <algorithm>
#include <string>

namespace operation {

enum class Phase { kIdle, kRunning, kDone, kFailed };
enum class Kind { kNone, kInstall, kWipe, kTask };

class Machine {
 public:
  static constexpr double kHold = 3.0;  // Done / Failed stay this long before Idle

  bool Begin(Kind kind, const std::string& name, double t) {
    if (phase_ == Phase::kRunning) return false;
    phase_ = Phase::kRunning, kind_ = kind, name_ = name, step_.clear(), detail_.clear();
    percent_ = 0, since_ = t, measured_ = false;
    return true;
  }
  bool Step(const std::string& text) {
    if (phase_ != Phase::kRunning) return false;
    step_ = text;
    return true;
  }
  // raw: the installer's own percent over its scopes; it can fall when a new scope opens.
  bool Progress(int raw) {
    if (phase_ != Phase::kRunning) return false;
    percent_ = std::max(percent_, std::clamp(raw, 0, 99));
    measured_ = true;
    return true;
  }
  bool End(bool ok, const std::string& detail, double t) {
    if (phase_ != Phase::kRunning) return false;
    phase_ = ok ? Phase::kDone : Phase::kFailed;
    if (ok) percent_ = 100;
    detail_ = detail, since_ = t;
    return true;
  }
  // Done / Failed -> Idle after the hold. The only way back to Idle.
  void Tick(double t) {
    if ((phase_ == Phase::kDone || phase_ == Phase::kFailed) && t - since_ >= kHold) phase_ = Phase::kIdle;
  }
  Phase phase() const { return phase_; }
  Kind kind() const { return kind_; }
  int percent() const { return percent_; }
  // It reported progress: its result shows a percent too (a wipe without one
  // shows none, so the panel does not grow a percent for its last seconds).
  bool measured() const { return measured_; }
  const std::string& name() const { return name_; }
  const std::string& step() const { return step_; }
  const std::string& detail() const { return detail_; }

 private:
  Phase phase_ = Phase::kIdle;
  Kind kind_ = Kind::kNone;
  std::string name_, step_, detail_;
  int percent_ = 0;
  double since_ = 0;
  bool measured_ = false;
};

}  // namespace operation
