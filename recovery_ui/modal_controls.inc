// Lab snapshot under updateMutex. Startup status belongs to Activity, not
// a modal. Only the credential pad accepts taps while this prompt is open.
void ScreenRecoveryUI::DescribeModal(lab_ui::Page& page) {
  if (!cred_open_) return;
  page.title = cred_title_;
  page.more_above = page.more_below = false;
  const auto keys = cred_pad_.Keys();
  for (size_t i = 0; i < keys.size(); ++i) {
    const auto& key = keys[i];
    const auto& r = key.r;
    const int action = key.action;
    const bool dot = action <= credential::kDot0;
    const bool printable = action > 0;
    // Press() moves focus onto the last tapped character. Never serialize
    // that character as selected, or the visited pattern dots.
    const bool selected = !dot && !printable && cred_pad_.focus == static_cast<int>(i);
    bool enabled = true;
    if (action == credential::kOk) enabled = cred_pad_.Ready();
    if (action == credential::kDel || action == credential::kClear) enabled = !cred_pad_.entry.empty();
    if (printable) enabled = cred_pad_.entry.size() < 64;
    // Dots are unlabelled on the canvas. Number by position, never by
    // traversal order. Key IDs follow actions as the keyboard changes.
    const auto label = dot ? "Dot " + std::to_string(credential::kDot0 - action + 1) : key.label;
    page.Add("credential." + std::to_string(action), label, r.x, r.y, r.w, r.h, selected, enabled);
  }
}
