#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include "../../recovery_ui/custom_image.h"
int main() {
  FILE* in = tmpfile();
  FILE* out = tmpfile();
  assert(in && out);
  const int a = fileno(in), b = fileno(out);
  const int size = 1024 * 1024 + 66;
  float progress = 0;
  auto update = [&](float p) { assert(p >= progress); progress = p; };
  assert(ftruncate(a, size) == 0);
  assert(!custom::flash(a, b, size, update));
  assert(pwrite(a, "ANDROID!", 8, 0) == 8);
  assert(!custom::flash(a, b, size - 1, update));
  assert(lseek(b, 0, SEEK_END) == 0);
  assert(custom::flash(a, b, size, update) && progress == 1);
  assert(lseek(b, 0, SEEK_END) == size);
  fclose(in);
  fclose(out);
}
