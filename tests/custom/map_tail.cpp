#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include "otautil/rangeset.h"

struct Check {
  explicit Check(bool value) { assert(value); }
  template <typename T> Check& operator<<(const T&) { return *this; }
};
#define CHECK(x) Check{bool(x)}
#define LOG(level) if (true) {} else std::cerr
#define PLOG(level) LOG(level)
#define CHECK_LT(a,b) CHECK((a)<(b))
#include "ranges.inc"

namespace android::base {
bool ReadFullyAtOffset(const std::vector<uint8_t>& store, uint8_t* out, size_t n, uint64_t start) {
  if (start > store.size() || n > store.size() - start) return false;
  memcpy(out, store.data() + start, n);
  return true;
}
}

struct FuseBlockDataProvider {
  uint64_t file_size_;
  uint32_t fuse_block_size_, source_block_size_;
  const std::vector<uint8_t>& fd_;
  RangeSet ranges_;
  bool ReadBlockAlignedData(uint8_t*, uint32_t, uint32_t) const;
};
#include "read.inc"

int main() {
  int checks = 0, errors = 0;
  for (unsigned unit : {512u, 4096u, 16384u}) {
    constexpr unsigned chunk = 65536;
    std::vector<uint8_t> disk(1024 * unit);
    for (size_t i = 0; i < disk.size(); ++i)
      disk[i] = static_cast<uint8_t>((i / unit == 900 ? 254 : i / unit == 10 ? 255 : (i / unit) % 251) + i % unit);
    for (unsigned start : {0u, 1u}) {
      for (unsigned full = 0; full < chunk / unit; ++full) {
        for (unsigned tail : {1u, unit / 2, unit - 1, unit}) {
          const unsigned prefix = start * chunk / unit + full;
          const unsigned n = full * unit + tail;
          for (unsigned final : {300 + prefix, 900u, 10u}) {
            FuseBlockDataProvider provider{start * chunk + n, chunk, unit, disk, {}};
            if (prefix) assert(provider.ranges_.PushBack({300, 300 + prefix}));
            assert(provider.ranges_.PushBack({final, final + 1}));
            std::vector<uint8_t> got(n), expected(n);
            memcpy(expected.data(), disk.data() + 300 * unit + start * chunk, full * unit);
            memcpy(expected.data() + full * unit, disk.data() + final * unit, tail);
            if (!provider.ReadBlockAlignedData(got.data(), n, start) || got != expected) ++errors;
            ++checks;
          }
        }
      }
    }
  }
  std::cout << "map tail: " << errors << " wrong reads in " << checks << " cases\n";
  return errors != 0;
}
