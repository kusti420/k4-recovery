#!/bin/bash
set -euo pipefail
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
sed -n -e '/^static constexpr int SDCARD_INSTALL_TIMEOUT = /p' -e '/^InstallResult InstallWithFuseFromPath(/,/^}/p' "${1:-install/fuse_install.cpp}" > "$out/sd_start.inc"
g++ -std=c++17 -Wall -Wextra -Werror -I"$out" "$(dirname "$0")/sd_start.cpp" -o "$out/check"
nm -u "$out/check" > "$out/symbols"
if grep -E ' U (fork|kill|waitpid|stat|sleep|_exit)@' "$out/symbols"; then exit 2; fi
"$out/check"
