// Check every exported rectangle against both the real renderer and Pad::Hit.
// Run with the theme IDs including default. Mutate the skip row after rendering
// to prove that a stale coordinate is detected even if a label still matches.
#include <set>
#include "theme_host.h"
#include "recovery_ui/lab_ui.h"

struct ModalUI : ScreenRecoveryUI {
  void DescribeModal(lab_ui::Page& page);
};
#define ScreenRecoveryUI ModalUI
#include "../../recovery_ui/modal_controls.inc"
#undef ScreenRecoveryUI

int main(int argc, char** argv) {
  const std::set<std::string> ids(argv + 1, argv + argc);
  if (ids.size() != 18 || !ids.count("default")) return 2;
  Surface surface(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(surface.get());
  int failures = 0, states = 0, controls = 0, moved = 0;
  for (const auto& id : ids) {
    ModalUI ui;
    if (!LoadThemeHost(ui, "themes/" + id, id)) return 2;
    ui.menu_ = nullptr;
    lab_ui::Page startup;
    ui.DescribeModal(startup);
    if (!startup.controls.empty()) return 1;
    ui.cred_open_ = true;
    ui.cred_title_ = "Unlock data";
    ui.cred_err_ = "private-error-token";
    for (int layout = 0; layout < 5; ++layout) {
      using credential::Kind;
      const auto kind = layout == 0 ? Kind::kPin : layout == 1 ? Kind::kPattern : Kind::kPassword;
      for (int state = 0; state < 4; ++state) {
        auto& pad = ui.cred_pad_;
        pad = {};
        pad.kind = kind;
        pad.shift = layout == 3;
        pad.sym = layout == 4;
        ui.cred_msg_ = state == 3 ? "Checking..." : "private-message-token";
        if (state == 1) pad.entry = "12";
        if (state == 2) pad.entry = kind == Kind::kPattern ? "1593" : "7351";
        pad.focus = state == 2 ? 3 : pad.OkIndex();
        ui.spans.clear();
        ui.DrawCredential();
        lab_ui::Page page;
        ui.DescribeModal(page);
        const auto keys = pad.Keys();
        ++states;
        auto check = [&](bool ok, const char* text) {
          if (!ok) {
            fprintf(stderr, "%s layout=%d state=%d: %s\n", id.c_str(), layout, state, text);
            ++failures;
          }
        };
        check(page.title == ui.cred_title_ && !page.more_above && !page.more_below, "wrong modal");
        if (keys.size() != page.controls.size()) return 1;
        const auto json = page.Json();
        check(json.find("private-") == std::string::npos, "private text");
        if (state == 2) {
          pad.entry = "2486";
          pad.focus = 5;
          lab_ui::Page alternate;
          ui.DescribeModal(alternate);
          check(json == alternate.Json(), "secret-dependent text or focus");
        }
        std::set<std::string> unique;
        for (size_t i = 0; i < keys.size(); ++i) {
          const auto& c = page.controls[i];
          const auto& key = keys[i];
          ++controls;
          const auto hit = [&](const lab_ui::Control& target) {
            return pad.Hit(target.x + target.w / 2, target.y + target.h / 2) == static_cast<int>(i);
          };
          check(hit(c) && c.x == key.r.x && c.y == key.r.y && c.w == key.r.w && c.h == key.r.h,
                "wrong hit box");
          check(!c.id.empty() && unique.insert(c.id).second && !c.label.empty(), "missing or duplicate control");
          if (!key.label.empty()) {
            check(c.label == key.label && std::any_of(ui.spans.begin(), ui.spans.end(), [&](const auto& s) {
              return s.text == c.label && key.r.in((s.x + s.r) / 2, s.y + s.h / 2);
            }), "label not drawn in target");
          }
          auto probe = pad;
          const auto result = probe.Press(static_cast<int>(i));
          bool enabled = result != credential::Result::kNone || probe.entry != pad.entry ||
                         probe.shift != pad.shift || probe.sym != pad.sym;
          // A drag beginning on a dot starts a new pattern even for a repeated dot.
          if (key.action <= credential::kDot0) enabled = probe.Trace(c.x + c.w / 2, c.y + c.h / 2, true);
          check(c.enabled == enabled, "wrong enabled state");
          check(c.selected == (state != 2 && key.action == credential::kOk), "wrong or private selection");
          if (key.action == credential::kSkip) {
            auto stale = c;
            stale.y -= stale.h;
            if (!hit(stale)) ++moved;
          }
        }
      }
    }
  }
  cairo_destroy(ctx);
  printf("modal: %zu themes, %d renders, %d controls, %d/%d moved rows detected, %d failures\n",
         ids.size(), states, controls, moved, states, failures);
  return failures || moved != states;
}
