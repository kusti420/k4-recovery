#!/bin/bash
# Host test of the /data unlock crypto (datadecrypt/lskf.h). Needs python3-cryptography.
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d tests/datadecrypt/run.XXXXXXXX)
trap 'rm -rf "$work"' EXIT
python3 -I tests/datadecrypt/gen_vectors.py "$work/vectors.h"
g++ -std=c++17 -Wall -Wextra -Werror -Wno-deprecated-declarations -I"$work" tests/datadecrypt/lskf_test.cpp -o "$work/lskf" -lcrypto
"$work/lskf"
