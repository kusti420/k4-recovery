#include <cassert>
#include "recovery_ui/size_text.h"
int main() {
  using size_text::Bytes;
  assert(Bytes(0) == "0.0 MiB");
  assert(Bytes(1) == "0.1 MiB");
  assert(Bytes(100 * 1024) == "0.1 MiB");
  assert(Bytes(12897485) == "12.3 MiB");
  assert(Bytes((1ULL << 30) - 1) == "1024.0 MiB");
  assert(Bytes(1ULL << 30) == "1.00 GiB");
  assert(Bytes(1320702444ULL) == "1.23 GiB");
  // Every KiB shown to users goes through Bytes: no "KiB received" left.
  FILE* f = fopen("recovery_ui/dashboard.inc", "r");
  assert(f);
  std::string s;
  char b[4096];
  size_t n;
  while ((n = fread(b, 1, sizeof(b), f)) > 0) s.append(b, n);
  fclose(f);
  assert(s.find("KiB received") == std::string::npos && s.find("size_text::Bytes(pick.push_bytes)") != std::string::npos);
  return 0;
}
