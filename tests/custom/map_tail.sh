#!/bin/bash
# Compile the production range and provider read methods against a host byte store.
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d tests/custom/tail.XXXXXXXX)
trap 'rm -rf "$work"' EXIT
sed -n -e '/^bool RangeSet::PushBack(/,/^}/p' -e '/^size_t RangeSet::GetBlockNumber(/,/^}/p' \
       -e '/^std::optional<RangeSet> RangeSet::GetSubRanges(/,/^}/p' otautil/rangeset.cpp >"$work/ranges.inc"
sed -n '/^bool FuseBlockDataProvider::ReadBlockAlignedData(/,/^}/p' fuse_sideload/fuse_provider.cpp >"$work/read.inc"
g++ -std=c++17 -Wall -Wextra -Werror -Iotautil/include -I"$work" tests/custom/map_tail.cpp -o "$work/check"
"$work/check"
