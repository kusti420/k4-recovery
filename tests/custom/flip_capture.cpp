// Flip capture (minui/flip_capture.h): request parsing, the /tmp cap, and the
// per-flip copy (half size, rect, RGB order), plus its cost per frame.
#include "cpu_clock.h"
#include "../../minui/flip_capture.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <vector>

using flip_capture::Plan;

int main() {
  const int W = 1080, H = 2400, PB = 4;
  Plan p;
  assert(flip_capture::Parse("120\n", W, H, &p).empty());
  assert(p.n == 120 && !p.rect && p.out_w == 540 && p.out_h == 1200 && p.frame_bytes == 540u * 1200 * 3);
  // 120 half frames fit in the recovery's 256 MB /tmp; 200 do not, and the refusal names a count that does.
  assert(flip_capture::Fits(p, 256ull << 20).empty());
  assert(flip_capture::Parse("200", W, H, &p).empty());
  std::string e = flip_capture::Fits(p, 256ull << 20);
  assert(!e.empty() && e.find("at most 129 frames") != std::string::npos);
  // Streaming: no /tmp cap (an install leaves ~35 MB), the FIFO must sit below /tmp/, records are parseable.
  assert(flip_capture::Parse("2000\nstream=/tmp/flips.fifo\n", W, H, &p).empty() && p.stream == "/tmp/flips.fifo");
  assert(!flip_capture::Parse("2001", W, H, &p).empty());
  assert(!flip_capture::Parse("30001\nstream=/tmp/flips.fifo", W, H, &p).empty());
  assert(flip_capture::Parse("30000\nstream=/tmp/flips.fifo", W, H, &p).empty());
  assert(p.n == 30000 && flip_capture::Record(29999, 123, 45, 999) == "FLIP 29999 123 45 999\n");
  assert(flip_capture::Fits(p, 35ull << 20).empty());
  assert(!flip_capture::Parse("5\nstream=/data/x\n", W, H, &p).empty());
  assert(!flip_capture::Parse("5\nstream=/tmp/../x\n", W, H, &p).empty());
  assert(flip_capture::Parse("5\nrect=0,0,10,10\nstream=/tmp/f\n", W, H, &p).empty() && p.rect && p.stream == "/tmp/f");
  assert(flip_capture::Record(7, 123, 45, 999) == "FLIP 0007 123 45 999\n");
  assert(!flip_capture::Parse("0", W, H, &p).empty());
  assert(!flip_capture::Parse("x", W, H, &p).empty());
  assert(!flip_capture::Parse("5\nrect=1000,0,100,10\n", W, H, &p).empty());  // past the right edge
  // x + w past INT_MAX: must be refused, not wrap negative and pass (Stage would read out of the buffer).
  assert(!flip_capture::Parse("5\nrect=10,0,2147483640,10\n", W, H, &p).empty());
  assert(!flip_capture::Parse("5\nrect=0,10,10,2147483640\n", W, H, &p).empty());
  assert(flip_capture::Parse("5\nrect=10,20,30,40\n", W, H, &p).empty());
  assert(p.rect && p.out_w == 30 && p.out_h == 40 && p.file_bytes == 30u * 40 * 3 + flip_capture::Header(p).size());

  // A surface whose pixel (x,y) is R=x&255, G=y&255, B=7 in BGRA (fmt 3) order, with row padding.
  const size_t rb = W * PB + 64;
  std::vector<uint8_t> src(rb * H);
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      uint8_t* q = &src[y * rb + x * PB];
      q[0] = 7, q[1] = y & 255, q[2] = x & 255, q[3] = 255;
    }
  flip_capture::Parse("1", W, H, &p);
  std::vector<uint8_t> dst(p.frame_bytes);
  flip_capture::Copy(p, src.data(), rb, PB, 3, dst.data());
  for (int y : { 0, 1, 599, 1199 })
    for (int x : { 0, 3, 539 }) {
      const uint8_t* d = &dst[(y * 540 + x) * 3];
      assert(d[0] == ((2 * x) & 255) && d[1] == ((2 * y) & 255) && d[2] == 7);
    }
  flip_capture::Parse("1\nrect=100,200,50,60", W, H, &p);
  dst.assign(p.frame_bytes, 0);
  flip_capture::Copy(p, src.data(), rb, PB, 3, dst.data());
  assert(dst[0] == 100 && dst[1] == 200 && dst[2] == 7);
  const uint8_t* last = &dst[(59 * 50 + 49) * 3];
  assert(last[0] == 149 && last[1] == ((259) & 255));

  // Stage (draw path, memcpy) + Convert (writer) gives the same frame as Copy.
  for (const char* req : { "1", "1\nrect=100,200,50,60" }) {
    flip_capture::Parse(req, W, H, &p);
    std::vector<uint8_t> a(p.frame_bytes), b(p.frame_bytes), st(flip_capture::StageBytes(p, PB));
    flip_capture::Copy(p, src.data(), rb, PB, 3, a.data());
    flip_capture::Stage(p, src.data(), rb, PB, st.data());
    flip_capture::Convert(p, st.data(), PB, 3, b.data());
    assert(a == b);
  }

  // Cost on the draw path: a half frame copy is far under the 8 ms frame budget on this PC
  // (the phone's number comes from index.txt on every capture).
  flip_capture::Parse("1", W, H, &p);
  dst.assign(p.frame_bytes, 0);
  SampleLoad();
  double t0 = CpuMs();
  std::vector<uint8_t> st(flip_capture::StageBytes(p, PB));
  for (int i = 0; i < 20; ++i) flip_capture::Stage(p, src.data(), rb, PB, st.data());
  double ms = (CpuMs() - t0) / 20;
  SampleLoad();
  printf("half frame stage %.2f ms\n", ms);
  assert(ms < 4 || !TimingQuiet());
  ReportTiming("flip_capture");
  return 0;
}
