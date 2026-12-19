// The Activity slab does not flip at the end of an install (owner, 2026-12-19:
// "flipping white and orange" in Brutalist; the slab colour is the panel state:
// 1 working = accent, 2 done = ok). Root cause: the panel re-derived its state
// each frame and took "percent >= 100" for Done; the installer opens a new
// progress scope after one reached 1.0, so Done came and went. Now one
// operation machine (operation.h) fed by lifecycle events.
// 1. The machine: backward transitions are rejected, the percent never falls.
// 2. A replay of the 9.3.230 installer's last steps through the real
//    ComputeActivity (dashboard.inc): the state never goes 2 -> 1, only the
//    result reaches 2, the percent never falls.
#include <cstdio>
#include <string>
#include <vector>
#include "mock_ui.h"

static int fails;
#define EXPECT(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

static void MachineRules() {
  using namespace operation;
  Machine m;
  EXPECT(!m.Step("x") && !m.Progress(10) && !m.End(true, "", 0));  // nothing runs
  EXPECT(m.Begin(Kind::kInstall, "rom.zip", 0) && m.phase() == Phase::kRunning);
  EXPECT(!m.Begin(Kind::kWipe, "data", 1));                           // no second Begin while running
  EXPECT(m.Progress(100) && m.percent() == 99);                       // a scope at 1.0 is not the result
  EXPECT(m.Progress(0) && m.percent() == 99);                         // a new scope: never falls
  EXPECT(m.End(true, "ok", 2) && m.phase() == Phase::kDone && m.percent() == 100);
  EXPECT(!m.End(false, "late", 3) && m.phase() == Phase::kDone);     // Done -> Failed rejected
  EXPECT(!m.Progress(10) && !m.Step("late") && m.percent() == 100);  // Done -> Running rejected
  m.Tick(2 + Machine::kHold - .1);
  EXPECT(m.phase() == Phase::kDone);
  m.Tick(2 + Machine::kHold);
  EXPECT(m.phase() == Phase::kIdle);
  EXPECT(m.Begin(Kind::kWipe, "data", 10) && m.percent() == 0);      // the next operation starts at 0
  EXPECT(m.End(false, "fail", 11) && m.phase() == Phase::kFailed);
}

static void Replay() {
  ScreenRecoveryUI ui;
  ui.show_text = true;
  ui.current_icon_ = ScreenRecoveryUI::EMPTY;  // the mock has no install icon: not ERROR, not ERASING
  ui.op_.Begin(operation::Kind::kInstall, "K4_UN1CA_9.3.230.zip", now());
  ui.progressBarType = ScreenRecoveryUI::DETERMINATE;
  struct Step { float p; const char* line; };
  // The last scopes of the 9.3.230 installer: to 1.0, a new scope 0 -> 0.3, the next 0 -> 1.0.
  const std::vector<Step> steps{ { 0, "Patching odm image" }, { .5f, nullptr }, { 1, nullptr },
                                 { 0, "Installing boot image..." }, { .3f, nullptr },
                                 { 0, "Clearing ART boot image artifacts..." }, { .5f, nullptr }, { 1, nullptr } };
  std::vector<int> states, percents;
  std::string seq;
  for (const auto& s : steps) {
    ui.progressScopeStart = 0, ui.progressScopeSize = 1, ui.progress = s.p;
    if (s.p > 0 || s.line) ui.op_.Progress(static_cast<int>(s.p * 100));  // update_progress_locked
    if (s.line) ui.op_.Step(s.line);                                        // Print
    frame += 6;
    const auto a = ui.ComputeActivity();
    states.push_back(a.state), percents.push_back(a.percent);
  }
  const size_t running = states.size();
  ui.op_.End(true, "Install complete", now());  // install.cpp has the result
  for (int k = 0; k < 4; ++k) {                    // Clearing BCB, automount lines, the reboot request
    frame += 6;
    const auto a = ui.ComputeActivity();
    states.push_back(a.state), percents.push_back(a.percent);
  }
  for (size_t i = 0; i < states.size(); ++i) seq += std::to_string(states[i]) + "/" + std::to_string(percents[i]) + " ";
  int bad = 0;
  for (size_t i = 1; i < states.size(); ++i) bad += (states[i - 1] == 2 && states[i] == 1) || percents[i] < percents[i - 1];
  for (size_t i = 0; i < running; ++i) bad += states[i] != 1;
  bad += states.back() != 2;
  if (bad) {
    fprintf(stderr, "FAIL install slab state/percent per step: %s\n", seq.c_str());
    ++fails;
  } else {
    printf("install slab: %s\n", seq.c_str());
  }
}

int main() {
  MachineRules();
  Replay();
  if (fails) return 1;
  printf("operation machine: forward only, percent rises only, done only on the result\n");
  return 0;
}
