#pragma once

// Owned by one recovery Device. The ADB listener is created inside this
// scope and joined before it ends. Rescue and unattended OTA never enter it.
class ManualInstall {
 public:
  bool active() const { return active_; }
  class Selection {
   public:
    explicit Selection(ManualInstall& state) : state_(state), previous_(state.active_) {
      state_.active_ = true;
    }
    Selection(const Selection&) = delete;
    Selection& operator=(const Selection&) = delete;
    ~Selection() { state_.active_ = previous_; }
   private:
    ManualInstall& state_;
    bool previous_;
  };
 private:
  bool active_ = false;
};
