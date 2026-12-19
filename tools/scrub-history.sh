#!/usr/bin/env bash
# Removes the known lab serial from every commit in this repository's history.
# DESTRUCTIVE: rewrites all commits, so every branch and worktree based on the
# old history must be finished or rebased first. Then force-push.
# Needs git-filter-repo. Usage: tools/scrub-history.sh --yes
set -eu
[ "${1:-}" = "--yes" ] || { echo "Rewrites history. Run with --yes."; exit 2; }
command -v git-filter-repo >/dev/null || { echo "git-filter-repo not installed"; exit 2; }
cd "$(git rev-parse --show-toplevel)"
[ -z "$(git status --porcelain)" ] || { echo "Working tree not clean"; exit 2; }

serial="R5CTA0E""S61J"
rules=$(mktemp); trap 'rm -f "$rules"' EXIT
# Same replacement in file contents and in commit messages.
printf '%s==>LAB_SERIAL\n' "$serial" > "$rules"

backup="refs-backup-$(date +%Y%m%d-%H%M%S).bundle"
git bundle create "../$backup" --all
echo "Backup bundle: ../$backup"

git filter-repo --force --replace-text "$rules" --replace-message "$rules"

left=$(git log --all --oneline -S "$serial" | wc -l)
echo "Commits still containing the serial: $left"
[ "$left" = 0 ] || exit 1
echo "Done. Check, then: git push --force --all && git push --force --tags"
