// The /data unlock page (credential_pad.h, credential.inc) in every theme and
// every kind: keys inside the page frame and apart, every key hit by a tap on
// its centre, labels inside their keys, the secret never drawn, Skip reachable
// by touch and by keys, pattern and PIN entry rules.
#include <cstdio>
#include <utility>
#include <string>
#include <vector>
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include "theme_host.h"
#include "retry.inc"

using credential::Kind;
using credential::Pad;
using credential::Result;

static int Find(const Pad& p, int action) {
  const auto keys = p.Keys();
  for (size_t i = 0; i < keys.size(); ++i)
    if (keys[i].action == action) return static_cast<int>(i);
  return -1;
}
static Result Tap(Pad& p, int action) {
  const auto keys = p.Keys();
  const int i = Find(p, action);
  assert(i >= 0);
  return p.Press(p.Hit(keys[i].r.x + keys[i].r.w / 2, keys[i].r.y + keys[i].r.h / 2));
}

static void Geometry(Kind kind, bool shift, bool sym) {
  Pad p;
  p.kind = kind;
  p.shift = shift;
  p.sym = sym;
  const auto keys = p.Keys();
  for (size_t i = 0; i < keys.size(); ++i) {
    const auto& r = keys[i].r;
    // Below the entry/error rows, above the Activity panel (1970), on screen.
    assert(r.x >= 0 && r.x + r.w <= 1080 && r.y >= credential::kErrorY + 60 && r.y + r.h <= 1970);
    assert(r.w >= 90 && r.h >= 130);  // finger sized
    assert(p.Hit(r.x + r.w / 2, r.y + r.h / 2) == static_cast<int>(i));
    for (size_t j = 0; j < i; ++j) {
      const auto& o = keys[j].r;
      assert(r.x + r.w <= o.x || o.x + o.w <= r.x || r.y + r.h <= o.y || o.y + o.h <= r.y);
    }
  }
  assert(Find(p, credential::kSkip) >= 0 && Find(p, credential::kOk) >= 0);
}

static void Behaviour() {
  Pad pin;
  for (char c : std::string("123")) assert(Tap(pin, c) == Result::kNone);
  assert(Tap(pin, credential::kOk) == Result::kNone);  // 3 digits: not yet
  Tap(pin, '0');
  assert(pin.entry == "1230" && pin.Masked() == "****");
  Tap(pin, credential::kDel);
  assert(pin.entry == "123");
  Tap(pin, '9');
  assert(Tap(pin, credential::kOk) == Result::kSubmit && pin.entry == "1239");
  pin.Wipe();
  assert(pin.entry.empty());

  Pad pw;
  pw.kind = Kind::kPassword;
  Tap(pw, credential::kShift);
  Tap(pw, 'A');  // one capital, then lower case again
  assert(!pw.shift);
  Tap(pw, 'b');
  Tap(pw, credential::kSym);
  Tap(pw, '!');
  Tap(pw, credential::kSym);
  Tap(pw, ' ');
  Tap(pw, '1');
  assert(pw.entry == "Ab! 1" && Tap(pw, credential::kOk) == Result::kSubmit);

  Pad pat;
  pat.kind = Kind::kPattern;
  for (int d : { 0, 1, 2 }) Tap(pat, credential::kDot0 - d);
  Tap(pat, credential::kDot0 - 1);  // a dot is used once
  assert(pat.entry == "123" && Tap(pat, credential::kOk) == Result::kNone);
  Tap(pat, credential::kDot0 - 4);
  assert(pat.entry == "1235" && Tap(pat, credential::kOk) == Result::kSubmit);
  Tap(pat, credential::kClear);
  assert(pat.entry.empty());
  // 1 -> 9 crosses 5, 9 -> 3 crosses 6, 3 -> 7 crosses the used 5: as on the lock screen.
  for (int d : { 0, 8, 2, 6 }) Tap(pat, credential::kDot0 - d);
  assert(pat.entry == "159637");
  Tap(pat, credential::kClear);
  Tap(pat, credential::kDot0 - 0);
  Tap(pat, credential::kDot0 - 5);  // knight move: nothing between
  assert(pat.entry == "16");
  // Drawn by dragging: down on 1, through 2 and 3, down to 6 (the L shape).
  {
    Pad d;
    d.kind = Kind::kPattern;
    auto at = [](int i, int dx, int dy) { return std::make_pair(540 + (i % 3 - 1) * credential::kPatternStep + dx,
                                                               credential::kPatternTop + (i / 3) * credential::kPatternStep + dy); };
    auto [x0, y0] = at(0, 0, 0);
    assert(d.Trace(x0, y0, true));
    for (int x = x0; x <= x0 + 2 * credential::kPatternStep; x += 20) d.Trace(x, y0 + 5, false);
    auto [x2, y2] = at(2, 0, 0);
    for (int y = y2; y <= y2 + credential::kPatternStep; y += 20) d.Trace(x2 - 4, y, false);
    assert(d.entry == "1236" && d.Ready() && d.OkIndex() >= 0);
    assert(!d.Trace(540, 100, true) && d.entry == "1236");  // off the grid: not a pattern touch
    assert(d.Trace(x0, y0, true) && d.entry == "1");        // a new drag starts over
    Pad pin;
    assert(!pin.Trace(x0, y0, true));                       // PIN pad: never traced
  }

  // Keys only: the focus walks over every key and wraps; Skip is reachable.
  for (Kind k : { Kind::kPin, Kind::kPassword, Kind::kPattern }) {
    Pad p;
    p.kind = k;
    const int n = static_cast<int>(p.Keys().size()), skip = Find(p, credential::kSkip);
    p.MoveFocus(-1);
    assert(p.focus == n - 1);
    p.MoveFocus(1);
    assert(p.focus == 0);
    for (int i = 0; i < skip; ++i) p.MoveFocus(1);
    assert(p.Press(p.focus) == Result::kSkip);
  }
}

int main(int argc, char** argv) {
  for (Kind k : { Kind::kPin, Kind::kPassword, Kind::kPattern })
    for (int m = 0; m < 3; ++m) Geometry(k, m == 1, m == 2);
  Behaviour();

  const std::string out = argc > 1 ? argv[1] : "";
  std::vector<std::string> themes{ "default" };
  for (int i = 2; i < argc; ++i) themes.push_back(argv[i]);
  Surface buffer(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1080, 2400), cairo_surface_destroy);
  ctx = cairo_create(buffer.get());
  int retry_hits = 0;
  const char* secret = "7351";
  for (const auto& id : themes) {
    ScreenRecoveryUI ui;
    assert(LoadThemeHost(ui, "themes/" + id, id));
    for (Kind k : { Kind::kPin, Kind::kPassword, Kind::kPattern }) {
      ui.cred_pad_ = Pad();
      ui.cred_pad_.kind = k;
      ui.cred_pad_.entry = k == Kind::kPattern ? "1593" : secret;
      ui.cred_pad_.focus = 4;
      ui.cred_title_ = "Unlock data";
      ui.cred_msg_ = std::string("Enter the screen lock ") + credential::Noun(k);
      // Use the same timeout text as the decrypt service adapter.
      ui.cred_err_ = RetryMessage(86400000);
      ui.cred_attempts_ = 2;
      ui.cred_open_ = true;
      ui.spans.clear();
      ui.DrawCredential();
      bool complete = false;
      for (const auto& span : ui.spans)
        if (span.text == ui.cred_err_ + " - 2 tries" && span.x >= 0 && span.r <= 1080 &&
            span.y >= credential::kFieldY + credential::kFieldH &&
            span.y + span.h <= credential::kPadTop) complete = true;
      if (!complete) {
        ++retry_hits;
        fprintf(stderr, "%s %s: incomplete retry label\n", id.c_str(), credential::Noun(k));
      }
      ui.cred_err_ = std::string("Wrong ") + credential::Noun(k);
      ui.cred_attempts_ = 2;
      ui.cred_open_ = true;
      ui.page_name_ = "Log";  // whatever page was open before: the headline must not keep it
      ui.spans.clear();
      ui.DrawCredential();
      bool err = false, skip = false, head = false;
      for (const auto& s : ui.spans) {
        if (s.x < 0 || s.r > 1080) { fprintf(stderr, "%s: \"%s\" off screen (%d..%d)\n", id.c_str(), s.text.c_str(), s.x, s.r); return 1; }
        assert(s.text.find(secret) == std::string::npos && s.text.find("1593") == std::string::npos);
        err |= s.text == std::string("Wrong ") + credential::Noun(k) + " - 2 tries";
        // Page text (not key labels) stays clear of the field and every key.
        if (s.y < credential::kFieldY + credential::kFieldH && s.y + s.h > credential::kFieldY &&
            s.text.find('*') == std::string::npos && s.text.find("dots") == std::string::npos) {
          fprintf(stderr, "%s: \"%s\" over the entry field\n", id.c_str(), s.text.c_str());
          return 1;
        }
        if (s.y < credential::kFieldY) {
          for (const auto& key : ui.cred_pad_.Keys())
            assert(!(s.y + s.h > key.r.y && s.y < key.r.y + key.r.h));
        }
        if (s.y > credential::kFieldY + credential::kFieldH && s.y < credential::kPadTop) {
          for (const auto& key : ui.cred_pad_.Keys())
            if (s.y + s.h > key.r.y && s.y < key.r.y + key.r.h) {
              fprintf(stderr, "%s: \"%s\" over key %s\n", id.c_str(), s.text.c_str(), key.label.c_str());
              return 1;
            }
          assert(s.y + s.h <= credential::kPadTop);
        }
        skip |= s.text == "Skip (leave data locked)";
        head |= s.text == "Unlock data" || s.text == "UNLOCK DATA";
        if (s.text == "Log" || s.text == "LOG") { fprintf(stderr, "%s: headline still \"Log\" on the unlock page\n", id.c_str()); return 1; }
      }
      if (!head) { fprintf(stderr, "%s: no \"Unlock data\" headline\n", id.c_str()); for (const auto& s : ui.spans) if (s.y < credential::kFieldY) fprintf(stderr, "  span \"%s\" y=%d\n", s.text.c_str(), s.y); return 1; }
      assert(err && skip);
      // Key labels stay inside their keys.
      for (const auto& key : ui.cred_pad_.Keys()) {
        if (key.label.empty()) continue;
        const int w = static_cast<int>(key.label.size()) * ui.TCW();
        if (w > key.r.w) {
          fprintf(stderr, "%s: label %s (%d px) wider than its key (%d px)\n", id.c_str(), key.label.c_str(), w, key.r.w);
          return 1;
        }
      }
      if (!out.empty()) {
        cairo_surface_flush(buffer.get());
        const std::string f = out + "/credential-" + id + "-" + credential::Noun(k) + ".png";
        assert(!cairo_surface_write_to_png(buffer.get(), f.c_str()));
      }
    }
  }
  cairo_destroy(ctx);
  printf("Retry: %zu cases, %d hits\n", themes.size() * 3, retry_hits);
  if (retry_hits) return 1;
  puts("PASS credential prompt: geometry, hit test, keys, entry rules, themes, secret never drawn");
}
