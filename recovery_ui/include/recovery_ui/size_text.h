#pragma once
// Byte counts shown to users: MiB with one decimal ("12.3 MiB"; any nonzero
// amount under 0.1 MiB reads "0.1 MiB"), GiB with two decimals from 1 GiB.
#include <cstdint>
#include <cstdio>
#include <string>

namespace size_text {
inline std::string Bytes(uint64_t b) {
  char buf[32];
  if (b >= (1ULL << 30)) {
    snprintf(buf, sizeof(buf), "%.2f GiB", static_cast<double>(b) / (1ULL << 30));
  } else {
    double m = static_cast<double>(b) / (1ULL << 20);
    if (b > 0 && m < 0.1) m = 0.1;
    snprintf(buf, sizeof(buf), "%.1f MiB", m);
  }
  return buf;
}
}  // namespace size_text
