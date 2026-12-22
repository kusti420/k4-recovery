#!/bin/bash
set -eu
echo 'static std::string RetryMessage(long ms) {'
echo '  std::string error;'
sed -n '/^    } else if (rc == 5) {/,/^    } else {/ { /^      error = /p; }' data_decrypt.cpp
echo '  return error;'
echo '}'
