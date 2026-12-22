// Locked command install. Run after generating installer_paths.inc and retry.inc
// as in run.sh. Arguments are the theme IDs including default.
// The gate owns the choice to proceed. Credential covers a preview until
// dismissal. Begin takes the preview over, and only menu entry releases it.
#include <set>
#include "theme_host.h"
#include "recovery_ui/command_unlock.h"
#include "recovery_ui/install_console.h"
#include "recovery_ui/ui_print.h"
#include "retry.inc"

#define LOG(x) std::ostream(nullptr)
struct LockUI : ScreenRecoveryUI {
  enum class OperationKind { kInstall, kWipe, kTask };
  double fling_v_ = 0;
  int console_bg_uses_ = 0;
  std::string console_bg_key_;
  bool command_preview_ = false;
  void Print(const char*, const char* text) {
    if (first_error_.empty() && sideload_status::IsErrorLine(text)) first_error_ = text;
    update_screen_locked();
  }
  void ShowText(bool value) { show_text = value; update_screen_locked(); }
  void update_screen_locked() {
    spans.clear();
    gr_color(0, 0, 0, 255);
    cairo_paint(ctx);
    if (cred_open_) DrawCredential();
    else if (console_open_) {
      page_name_ = "Console";
      DrawBackdrop();
      DrawPageHeader(true, false);
      DrawConsoleCard();
      DrawActivity();
      DrawConsole();
    } else {
      activity_ = ComputeActivity();
    }
  }
#define TEST_LOCK_TRANSITIONS
#include "installer_paths.inc"
#undef TEST_LOCK_TRANSITIONS
};
#undef LOG

int main(int argc, char** argv) {
  std::set<std::string> ids(argv + 1, argv + argc);
  if (ids.size() != 18 || !ids.count("default")) return 2;
  Surface surface(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(surface.get());
  int checks = 0, hits = 0;
  enum Path { Skip, SetupError, Failed, Success };
  for (const auto& id : ids) {
    for (auto kind : {credential::Kind::kPin, credential::Kind::kPassword, credential::Kind::kPattern}) {
      for (Path path : {Skip, SetupError, Failed, Success}) {
        LockUI ui;
        if (!LoadThemeHost(ui, "themes/" + id, id)) return 2;
        ui.menu_ = nullptr;
        auto check = [&](bool ok, const char* why) {
          ++checks;
          if (!ok) {
            ++hits;
            fprintf(stderr, "%s %s path %d: %s [%s, %s]\n", id.c_str(), credential::Noun(kind),
                    int(path), why, ui.activity_.label.c_str(), ui.activity_.detail.c_str());
          }
        };
        auto shown = [&](const std::string& value) {
          return std::any_of(ui.spans.begin(), ui.spans.end(), [&](const auto& s) { return s.text == value; });
        };
        // A Console tap can close the preview between ShowText and
        // AskCredential. Preserve that choice until the install takes over.
        if (path == Success || path == Skip) {
          LockUI closed;
          if (!LoadThemeHost(closed, "themes/" + id, id)) return 2;
          closed.menu_ = nullptr;
          closed.BeforeUnlock();
          closed.console_open_ = closed.install_console_ = false;  // OnInstallInput kClose
          closed.OpenPrompt(kind, "Unlock data", "Enter screen lock", "", 0);
          if (path == Skip) closed.SkipPrompt();
          else closed.EndCredential();
          check(!closed.cred_open_ && !closed.console_open_ && !closed.install_console_,
                "closed preview reopened as a raw log console");
          if (path == Success) {
            closed.BeginOperation(LockUI::OperationKind::kInstall, "rom.zip");
            closed.UpdaterUiPrint("ui_print K4", 8);
            check(closed.console_open_ && closed.install_console_ && closed.console_lines_.size() == 1 &&
                  closed.console_lines_[0].text == "K4", "closed preview blocked installer output");
          }
        }
        command_unlock::Hooks hooks;
        hooks.locked = [] { return true; };
        hooks.prompt = [&] {
          ui.BeforeUnlock();
          check(ui.install_console_ && ui.console_open_, "LOG before prompt");
          const auto prompt = std::string("Enter the screen lock ") + credential::Noun(kind);
          ui.OpenPrompt(kind, "Unlock data", prompt, "", 0);
          check(ui.cred_open_ && !ui.console_open_ && shown(prompt), "preview owns prompt input");
          ui.OpenPrompt(kind, "Unlock data", prompt, RetryMessage(30000), 2);
          check(shown("Try again in 30 s - 2 tries") && shown("Skip (leave data locked)") &&
                ui.page_name_ == "Unlock data", "retry overwritten");
          if (path == Success) {
            // A covered preview cannot select the Console button on a prompt.
            // Compare the same modal with and without the preview underneath.
            auto pixels = [&]() {
              cairo_surface_flush(surface.get());
              const auto* data = cairo_image_surface_get_data(surface.get());
              return std::vector<unsigned char>(data, data + 2400 * cairo_image_surface_get_stride(surface.get()));
            };
            const auto covered = pixels();
            if (const char* out = getenv("SW_LOCK_OUT"); out && kind == credential::Kind::kPin) {
              const auto name = std::string(out) + "/" + id + ".png";
              check(cairo_surface_write_to_png(surface.get(), name.c_str()) == CAIRO_STATUS_SUCCESS,
                    "cannot write prompt capture");
            }
            const bool previous = ui.console_open_;
            ui.console_open_ = false;
            ui.update_screen_locked();
            check(covered == pixels(), "hidden preview changes credential pixels");
            ui.console_open_ = previous;
          }
          ui.cred_err_.clear();
          ui.cred_msg_ = "Checking...";
          ui.update_screen_locked();
          check(ui.cred_open_ && !ui.console_open_ && shown("Checking...") && !shown("Try again in 30 s - 2 tries"), "stale retry");
          if (path == Skip) {
            ui.SkipPrompt();
            check(!ui.cred_open_ && ui.console_open_, "skip did not release modal");
            return false;
          }
          ui.EndCredential();
          check(ui.console_open_ && ui.install_console_ && !ui.cred_open_ && !shown("Checking..."),
                "wrong page after unlock");
          return true;
        };
        std::string message;
        auto result = command_unlock::Prepare("/sdcard/rom.zip", hooks, &message);
        check((result == command_unlock::Gate::kSkipped) == (path == Skip), "wrong gate");
        if (path == Skip) ui.Print("%s", message.c_str());
        if (path == Failed || path == Success) {
          ui.BeginOperation(LockUI::OperationKind::kInstall, "rom.zip");
          ui.UpdaterUiPrint("ui_print K4", 8);
          ui.EndOperation(path == Success, path == Success ? "done" : "failed");
        }
        if (path != Success) ui.Print("%s", "Installation aborted.");
        ui.FinishPreview();
        ui.ShowText(command_unlock::ShowMenuAfter(path == Success));
        if (path == Skip || path == SetupError) {
          check(!ui.install_console_ && !ui.console_open_ && ui.show_text, "preview masks failure");
          ui.current_icon_ = LockUI::ERROR;
          ui.update_screen_locked();
          check(ui.activity_.state == 3 && ui.activity_.detail == (path == Skip ? message : "Installation aborted."),
                "failure reason lost");
        } else {
          check(ui.install_console_ && ui.console_open_ && ui.console_lines_.size() == 1 &&
                ui.console_lines_[0].text == "K4", "installer output lost or contaminated");
          check(ui.activity_.state == (path == Success ? 2 : 3), "wrong result");
          if (path == Success) {
            check(!ui.show_text, "success blocks reboot");
            continue;
          }
          check(install_console::EnterMenu(ui.console_open_, ui.install_console_), "menu missed handoff");
        }
        ui.BeginOperation(LockUI::OperationKind::kInstall, "next.zip");
        check(ui.activity_.state == 1 && ui.console_lines_.empty() && ui.first_error_.empty(),
              "stale result or installer text on first frame of retry");
      }
    }
  }
  cairo_destroy(ctx);
  printf("Locked install: %zu themes x 3 credentials x 4 outcomes, %d checks, %d hits\n",
         ids.size(), checks, hits);
  return hits != 0;
}
