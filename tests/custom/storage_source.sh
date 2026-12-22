#!/bin/bash
# Run from the recovery root. Pass an old commit to replay the same fixture.
set -euo pipefail
out=$(mktemp -d tests/custom/storage.XXXXXXXX)
trap 'rm -rf "$out"' EXIT
src=.
if [[ -n ${1:-} ]]; then
  src=$out/source
  mkdir "$src"
  git archive "$1" recovery.cpp recovery_ui etc/init.rc | tar -x -C "$src"
fi
sed -n '/^static std::vector<custom_files::Place> StoragePlaces(/,/^}/p' "$src/recovery.cpp" > "$out/places.inc"
sed -n '/^  \/\/ Last folder used/,/^  auto path = BrowseDirectory/{ /auto path = BrowseDirectory/!p; }' "$src/recovery.cpp" > "$out/start.inc"
sed -n '/chosen == install_ux::kSaveLog/,/^    } else {/{ /chosen == install_ux::kSaveLog/d; /^    } else {/d; p; }' "$src/recovery.cpp" > "$out/save.inc"
g++ -std=c++17 -Wall -Wextra -Werror -I"$src/recovery_ui/include" -I"$out" tests/custom/storage_source.cpp -o "$out/check"
mkdir -p "$out/root"/{tmp,proc/self,storage/card,data/media/0/Download}
while read -r dir; do
  mkdir -p "$out/root$dir"
done < <(awk '$1=="mkdir" {print $2}' "$src/etc/init.rc")
test -d "$out/root/sdcard"
unshare -r "$out/check" "$out/root"
# New consumers must not independently choose Android aliases or hardcode user 0.
if grep -rnE --include='*.cpp' --include='*.h' --exclude=command_unlock.h '^[[:space:]]*[^ /].*"[^"]*/(sdcard|data/media/0|storage/emulated/0)(/|")' "$src/recovery.cpp" "$src/recovery_ui"; then
  exit 1
fi
