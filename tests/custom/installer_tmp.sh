#!/bin/bash
set -eu
out=$(mktemp -d tests/custom/tmpcheck.XXXXXXXX)
trap 'rm -rf "$out"' EXIT
flags=()
if grep -q 'install_tmp::Mount(' install/install.cpp; then flags=(-DK4_TMP_TEST); fi
g++ -std=c++17 -Wall -Wextra -Werror "${flags[@]}" tests/custom/installer_tmp.cpp -o "$out/check"
unshare -rm bash -ec 'mount --make-rprivate /; mount -t tmpfs -o size=256m tmpfs /tmp; exec "$1"' check "$out/check"
