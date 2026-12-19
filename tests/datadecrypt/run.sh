#!/bin/bash
# Host test of the /data unlock crypto (datadecrypt/lskf.h). Needs python3-cryptography.
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d tests/datadecrypt/run.XXXXXXXX)
trap 'rm -rf "$work"' EXIT
python3 -I tests/datadecrypt/gen_vectors.py "$work/vectors.h"
g++ -std=c++17 -Wall -Wextra -Werror -Wno-deprecated-declarations -I"$work" tests/datadecrypt/lskf_test.cpp -o "$work/lskf" -lcrypto
"$work/lskf"
g++ -std=c++17 -Wall -Wextra -Werror tests/datadecrypt/qsee_node_test.cpp -o "$work/qsee_node"
"$work/qsee_node" ${VENDOR_UEVENTD:+"$VENDOR_UEVENTD"}
# StartQsee must hand the nodes to system:drmrpc before qseecomd runs.
awk '/^static bool StartQsee/{s=1} s&&/qsee_node::Prepare/{p=1} s&&/execl\("\/tmp\/qseecomd"/{exit !p}' datadecrypt/datadecrypt.cpp || {
  echo "FAIL datadecrypt.cpp: StartQsee runs qseecomd before qsee_node::Prepare" >&2; exit 1; }
echo "datadecrypt: ok"
