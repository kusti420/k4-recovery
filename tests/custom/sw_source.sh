#!/bin/bash
# Exercise the real non-A/B argument list, mount routing and /tmp rewriting.
set -euo pipefail
if [[ ${1:-} == --run ]]; then
  mount --make-rprivate /
  cd "$2"
  mkdir root
  mount -t tmpfs -o size=8m tmpfs root
  mkdir root/{tmp,proc,cache,sideload}
  mount --rbind /proc root/proc
  mount -t tmpfs -o size=256m tmpfs root/tmp
  cp check root/tmp/update-binary
  exec ./check root
fi
out=$(mktemp -d tests/custom/swsource.XXXXXXXX)
trap 'rm -rf "$out"' EXIT
src=install/install.cpp
for route in recovery.cpp recovery_ui/custom_install_queue.h install/fuse_install.cpp; do
  grep -F 'InstallWithFuseFromPath(path, device)' "$route" >/dev/null
done
for route in install/{adb,fuse}_install.cpp; do
  grep -F 'Package::CreateFilePackage(FUSE_SIDELOAD_HOST_PATHNAME' "$route" >/dev/null
done
grep -F 'android::base::Pipe(&pipe_read, &pipe_write, 0)' "$src" >/dev/null
grep 'constexpr.* FUSE_SIDELOAD_HOST_PATHNAME =' fuse_sideload/include/fuse_sideload.h > "$out/route.inc"
sed -n '/^bool SetupPackageMount(/,/^}/p' "$src" >> "$out/route.inc"
sed -n '/^bool SetUpNonAbUpdateCommands(/,/^}/p' "$src" | sed -n '/^  \*cmd = {/,/^  return true;/p' > "$out/args.inc"
sed -n '/^    for (auto\& arg : args) {/,/^    }/p' "$src" > "$out/rewrite.inc"
if [[ ${1:-} == --plant ]]; then
  # Losing argument rewriting hides both the updater and any shared /tmp ZIP.
  : > "$out/rewrite.inc"
fi
g++ -std=c++17 -static -Wall -Wextra -Werror -I"$out" tests/custom/sw_source.cpp -o "$out/check"
unshare -rm bash "$0" --run "$out"
