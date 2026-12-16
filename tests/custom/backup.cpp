#define CUSTOM_BACKUP_HOST
#include <cassert>

#include "../../recovery_ui/custom_backup.h"
int main() {
  using namespace image_backup;
  FILE* a = tmpfile();
  FILE* b = tmpfile();
  assert(a && b);
  int src = fileno(a), out = fileno(b);
  auto progress = [](float) {};
  const std::string id = "a52sxq:abc:boot";
  assert(!transfer(src, out, 0, id, false, progress));
  const size_t n = 1048577;
  std::vector<uint8_t> data(n, 42), check(n);
  assert(write(src, data.data(), n) == ssize_t(n));
  int readonly =
      open(("/proc/self/fd/" + std::to_string(out)).c_str(), O_RDONLY);
  assert(readonly >= 0);
  assert(!transfer(src, readonly, n, id, false, progress));
  close(readonly);
  assert(transfer(src, out, n, id, false, progress));
  assert(!transfer(src, out, n, id, false, progress));
  assert(ftruncate(src, 0) == 0 && ftruncate(src, n) == 0);
  assert(!transfer(src, out, n, "a52sxq:def:boot", true, progress));
  assert(!transfer(src, out, n, "a52sxq:abc:recovery", true, progress));
  assert(!transfer(src, out, n - 1, id, true, progress));
  assert(pread(src, check.data(), n, 0) == ssize_t(n) &&
         check == std::vector<uint8_t>(n));
  assert(transfer(src, out, n, id, true, progress));
  assert(pread(src, check.data(), n, 0) == ssize_t(n) && check == data);
  assert(pwrite(out, "X", 1, 100) == 1);
  assert(!transfer(src, out, n, id, true, progress));
  assert(ftruncate(out, n - 1) == 0);
  assert(!transfer(src, out, n, id, true, progress));
  assert(pread(src, check.data(), n, 0) == ssize_t(n) && check == data);
  fclose(a);
  fclose(b);
}
