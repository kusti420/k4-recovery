#pragma once
// Device tests: record every flipped frame (minui/graphics.cpp gr_flip).
//
// /tmp/flips.req holds a count N and optionally a line "rect=x,y,w,h". The next
// N flips are each recorded: a copier thread reads the shown buffer's rows into a
// small in-memory ring while the next frame is drawn, and a writer thread stores
// them (2x2 decimated to half size, or the rectangle at full size) as 3-byte RGB as /tmp/flips/NNNN.raw ("MINUIRAW W H ROW_BYTES 3 0\n" then
// the rows, the screenshot format with RGB order). /tmp/flips/index.txt gets one
// line per frame: "seq flip_us wait_us copy_us" (wait: what the draw path paid;
// copy: the off-path read of the shown buffer); /tmp/flips/done is written at the
// end with "captured N dropped D". A request that does not fit in /tmp (free
// space minus a margin) is refused with /tmp/flips/error and nothing is copied.
// Header only so tests/custom/flip_capture.cpp can test it on the host.
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <string>

namespace flip_capture {

constexpr const char* kRequest = "/tmp/flips.req";
constexpr const char* kDir = "/tmp/flips";
constexpr int kMaxFrames = 2000;
constexpr uint64_t kMargin = 16ull << 20;  // left free in /tmp for everything else
constexpr int kRing = 8;                   // frames held in RAM between the draw path and the writer

struct Plan {
  int n = 0;
  bool rect = false;
  int x = 0, y = 0, w = 0, h = 0;  // source area
  int out_w = 0, out_h = 0;        // stored frame
  size_t frame_bytes = 0;          // stored pixel bytes per frame
  size_t file_bytes = 0;           // with header
};

inline std::string Header(const Plan& p) {
  char b[96];
  snprintf(b, sizeof(b), "MINUIRAW %d %d %d 3 0\n", p.out_w, p.out_h, p.out_w * 3);
  return b;
}

// Parses the request against a surface of sw x sh. Returns "" or why it is refused.
inline std::string Parse(const std::string& text, int sw, int sh, Plan* p) {
  *p = Plan();
  if (sscanf(text.c_str(), "%d", &p->n) != 1 || p->n <= 0 || p->n > kMaxFrames)
    return "first line must be a frame count 1.." + std::to_string(kMaxFrames);
  size_t r = text.find("rect=");
  if (r != std::string::npos) {
    if (sscanf(text.c_str() + r, "rect=%d,%d,%d,%d", &p->x, &p->y, &p->w, &p->h) != 4 || p->x < 0 ||
        p->y < 0 || p->w <= 0 || p->h <= 0 || p->x + p->w > sw || p->y + p->h > sh)
      return "rect=x,y,w,h must lie inside " + std::to_string(sw) + "x" + std::to_string(sh);
    p->rect = true;
    p->out_w = p->w;
    p->out_h = p->h;
  } else {
    p->w = sw;
    p->h = sh;
    p->out_w = sw / 2;
    p->out_h = sh / 2;
  }
  p->frame_bytes = static_cast<size_t>(p->out_w) * p->out_h * 3;
  p->file_bytes = p->frame_bytes + Header(*p).size();
  return "";
}

// "" when N frames fit in |free_bytes| of /tmp with kMargin to spare.
inline std::string Fits(const Plan& p, uint64_t free_bytes) {
  uint64_t need = static_cast<uint64_t>(p.n) * (p.file_bytes + 64) + kMargin;
  if (need <= free_bytes) return "";
  return "needs " + std::to_string(need >> 20) + " MB of /tmp, " + std::to_string(free_bytes >> 20) +
         " MB free: ask for at most " +
         std::to_string(free_bytes > kMargin ? (free_bytes - kMargin) / (p.file_bytes + 64) : 0) + " frames";
}

// Byte offsets of R, G, B in a source pixel for minui's PixelFormat
// (0 UNKNOWN, 1 ABGR, 2 RGBX, 3 BGRA, 4 ARGB, 5 RGBA, 6 BGRX: memory order, as raw2png.py reads it).
inline void Order(int fmt, int o[3]) {
  static const int t[7][3] = { { 0, 1, 2 }, { 0, 1, 2 }, { 0, 1, 2 }, { 2, 1, 0 },
                               { 1, 2, 3 }, { 0, 1, 2 }, { 2, 1, 0 } };
  const int* s = t[(fmt >= 0 && fmt < 7) ? fmt : 0];
  o[0] = s[0], o[1] = s[1], o[2] = s[2];
}

// The draw path: memcpy of the rows the frame needs (every second row, or the
// rect's rows and columns) into |stage| (StageBytes). The display buffer is
// uncached on the phone, so per-pixel reads there cost 14 ms a frame; long row
// copies are a fraction of that. Convert() makes the stored frame off the draw path.
inline size_t StageRowBytes(const Plan& p, int pb) {
  return static_cast<size_t>(p.w) * pb;
}
inline size_t StageBytes(const Plan& p, int pb) {
  return StageRowBytes(p, pb) * p.out_h;
}
inline void Stage(const Plan& p, const uint8_t* src, size_t row_bytes, int pb, uint8_t* stage) {
  const int step = p.rect ? 1 : 2;
  const size_t n = StageRowBytes(p, pb);
  for (int y = 0; y < p.out_h; ++y)
    memcpy(stage + y * n, src + static_cast<size_t>(p.y + y * step) * row_bytes + static_cast<size_t>(p.x) * pb, n);
}
// Staged rows to 3-byte RGB (every second pixel unless rect).
inline void Convert(const Plan& p, const uint8_t* stage, int pb, int fmt, uint8_t* dst) {
  int o[3];
  Order(fmt, o);
  const size_t adv = static_cast<size_t>(pb) * (p.rect ? 1 : 2), n = StageRowBytes(p, pb);
  for (int y = 0; y < p.out_h; ++y) {
    const uint8_t* s = stage + y * n;
    uint8_t* d = dst + static_cast<size_t>(y) * p.out_w * 3;
    for (int x = 0; x < p.out_w; ++x, s += adv, d += 3) d[0] = s[o[0]], d[1] = s[o[1]], d[2] = s[o[2]];
  }
}

// Both steps at once (host tests): the rect at full size, or every second pixel of every second row.
inline void Copy(const Plan& p, const uint8_t* src, size_t row_bytes, int pb, int fmt, uint8_t* dst) {
  int o[3];
  Order(fmt, o);
  const int step = p.rect ? 1 : 2;
  for (int y = 0; y < p.out_h; ++y) {
    const uint8_t* s = src + static_cast<size_t>(p.y + y * step) * row_bytes + static_cast<size_t>(p.x) * pb;
    uint8_t* d = dst + static_cast<size_t>(y) * p.out_w * 3;
    const size_t adv = static_cast<size_t>(pb) * step;
    for (int x = 0; x < p.out_w; ++x, s += adv, d += 3) {
      d[0] = s[o[0]];
      d[1] = s[o[1]];
      d[2] = s[o[2]];
    }
  }
}

}  // namespace flip_capture
