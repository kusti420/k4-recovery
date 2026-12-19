#!/usr/bin/env bash
# Release check: fails if the tracked tree contains device serials, home paths,
# non-noreply emails, private paths or files over 20 MB, and reports whether
# the history still holds the known lab serial. Usage: tools/release-check.sh
set -u
cd "$(git rev-parse --show-toplevel)" || exit 2
self=tools/release-check.sh
scrub=tools/scrub-history.sh
fail=0
hit() { echo "FAIL: $1"; printf '%s\n' "$2" | head -20; fail=1; }

grep_tree() { git grep -nIE "$1" -- . ":!$self" ":!$scrub"; }

out=$(grep_tree 'R5C[A-Z0-9]{8}'); [ -n "$out" ] && hit "device serial" "$out"
out=$(grep_tree '/home/'); [ -n "$out" ] && hit "/home/ path" "$out"
# Binary files are not searched by -I: list tracked compiled caches separately.
out=$(git ls-files | grep -E '(^|/)__pycache__/|\.pyc$'); [ -n "$out" ] && hit "compiled cache in tree" "$out"

# Private paths of the build host and agent setup.
out=$(grep_tree '(~|\$HOME)/(agents|git|Pictures)/|/mnt/B1|claude-handoff|agents/worktrees|\.claude/|\.codex/')
[ -n "$out" ] && hit "private path" "$out"

# Emails: only noreply, plus the upstream addresses already in AOSP/LineageOS
# sources and font licences.
allow='noreply|@google\.com|@android\.com|@intel\.com|@tungstengraphics\.com|@codeaurora\.org|firstname\.lastname@gmail\.com|peter\.hull@oikoi\.com|@[0-9.]+\.so'
out=$(git grep -noIE '[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+(\.[A-Za-z0-9-]+)*\.[A-Za-z]{2,}' -- . ":!$self" ":!$scrub" |
      grep -vE "$allow")
[ -n "$out" ] && hit "non-noreply email" "$out"

# Files over 20 MB.
out=$(git ls-files -z | xargs -0 stat -c '%s %n' 2>/dev/null | awk '$1 > 20*1024*1024')
[ -n "$out" ] && hit "file over 20 MB" "$out"

# History: the known lab serial (kept split so this file never matches itself).
serial="R5CTA0E""S61J"
n=$(git log --all --oneline -S "$serial" | wc -l)
if [ "$n" -gt 0 ]; then
  hit "serial in history ($n commits); run tools/scrub-history.sh" \
      "$(git log --all --oneline -S "$serial")"
fi

[ "$fail" = 0 ] && echo "release-check: clean"
exit "$fail"
