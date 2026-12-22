#pragma once

#include <functional>
#include <utility>

// Owned by one recovery Device. The ADB listener is created inside this
// scope and joined before it ends. Rescue retains kOff even with a start hook.
//
// A failed install check is decided here:
// - outside a manual install (OTA, rescue): stop, as stock recovery does;
// - attended (Install menu, ADB sideload from the menu): ask, default No;
// - unattended (--sideload started by the PC, nobody at the screen): only an
//   unsigned zip that names this device continues; everything else stops.
class ManualInstall {
 public:
  enum class Mode { kOff, kAttended, kUnattended };
  enum class Risk { kUnsigned, kWrongDevice, kDowngrade, kSplDowngrade, kBuildTag };
  enum class Verdict { kStop, kAsk, kContinue };

  bool active() const { return mode_ != Mode::kOff; }
  Mode mode() const { return mode_; }

  Verdict Decide(Risk risk, bool zip_names_this_device) const {
    switch (mode_) {
      case Mode::kAttended:
        return Verdict::kAsk;
      case Mode::kUnattended:
        return risk == Risk::kUnsigned && zip_names_this_device ? Verdict::kContinue
                                                                 : Verdict::kStop;
      case Mode::kOff:
        break;
    }
    return Verdict::kStop;
  }

  static const char* Reason(Risk risk) {
    switch (risk) {
      case Risk::kUnsigned:
        return "The zip's signature is not trusted by this recovery";
      case Risk::kWrongDevice:
        return "The zip is made for a different device";
      case Risk::kDowngrade:
        return "The zip is older than the installed build (downgrade)";
      case Risk::kSplDowngrade:
        return "The zip has an older security patch (downgrade)";
      case Risk::kBuildTag:
        return "The zip is signed for a different build type";
    }
    return "The zip failed an install check";
  }

  // A queue shares one BCB marker. Opening a menu or waiting for the host
  // never consumes this hook. Command-line OTA owns its own retry arguments.
  void Start() {
    if (on_start_) std::exchange(on_start_, nullptr)();
  }

  class Selection {
   public:
    explicit Selection(ManualInstall& state, Mode mode = Mode::kAttended,
                       std::function<void()> on_start = {})
        : state_(state), previous_(state.mode_), previous_start_(std::move(state.on_start_)) {
      state_.mode_ = mode;
      state_.on_start_ = std::move(on_start);
    }
    Selection(const Selection&) = delete;
    Selection& operator=(const Selection&) = delete;
    ~Selection() {
      state_.mode_ = previous_;
      state_.on_start_ = std::move(previous_start_);
    }
   private:
    ManualInstall& state_;
    Mode previous_;
    std::function<void()> previous_start_;
  };
 private:
  std::function<void()> on_start_;
  Mode mode_ = Mode::kOff;
};
