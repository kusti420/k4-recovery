#pragma once
#include <cerrno>
#include <cstdint>
#include <algorithm>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace custom {
// Only full, ordinary Android boot images. Stage bytes before touching the destination.
template <class Progress>
bool flash(int input, int output, uint64_t capacity, Progress notify) {
  struct stat st{};
  if (fstat(input, &st) || !S_ISREG(st.st_mode) || st.st_size < 4096 ||
      static_cast<uint64_t>(st.st_size) > capacity || st.st_size > 128 * 1024 * 1024) return false;
  std::vector<char> image(st.st_size);
  for (size_t i = 0; i < image.size();) {
    auto n = TEMP_FAILURE_RETRY(pread(input, image.data() + i, image.size() - i, i));
    if (n <= 0) return false;
    i += n;
  }
  if (!std::equal(image.begin(), image.begin() + 8, "ANDROID!")) return false;
  std::vector<char> check(1024 * 1024);
  for (size_t i = 0; i < image.size();) {
    auto n = TEMP_FAILURE_RETRY(pwrite(output, image.data() + i, std::min(check.size(), image.size() - i), i));
    if (n <= 0) return false;
    i += n;
    notify(0.5f * i / image.size());
  }
  if (fsync(output)) return false;
  for (size_t i = 0; i < image.size();) {
    auto n = TEMP_FAILURE_RETRY(pread(output, check.data(), std::min(check.size(), image.size() - i), i));
    if (n <= 0 || !std::equal(check.begin(), check.begin() + n, image.begin() + i)) return false;
    i += n;
    notify(0.5f + 0.5f * i / image.size());
  }
  return true;
}
}  // namespace custom
