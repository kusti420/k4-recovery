/*
 * Copyright (C) 2007 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "graphics.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <signal.h>
#include <pthread.h>
#include <sys/statvfs.h>
#include <time.h>

#include <algorithm>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <android-base/properties.h>

#include "graphics_drm.h"
#include "graphics_drm_qti.h"
#include "graphics_fbdev.h"
#include "flip_capture.h"
#include "minui/minui.h"

static GRFont* gr_font = nullptr;
static GRFont* gr_font_menu = nullptr;
static MinuiBackend* gr_backend = nullptr;

static int overscan_offset_x = 0;
static int overscan_offset_y = 0;

static uint32_t gr_current = ~0;

// gr_draw is owned by backends.
static GRSurface* gr_draw = nullptr;
static GRRotation rotation = GRRotation::NONE;
static GRRotation touch_rotation = GRRotation::NONE;
static PixelFormat pixel_format = PixelFormat::UNKNOWN;
// The graphics backend list that provides fallback options for the default backend selection.
// For example, it will fist try DRM, then try FBDEV if DRM is unavailable.
constexpr auto default_backends = { GraphicsBackend::DRM, GraphicsBackend::FBDEV };

static bool outside(int x, int y) {
  auto swapped = (rotation == GRRotation::LEFT || rotation == GRRotation::RIGHT);
  return x < 0 || x >= (swapped ? gr_draw->height : gr_draw->width) || y < 0 ||
         y >= (swapped ? gr_draw->width : gr_draw->height);
}

const GRFont* gr_sys_font() {
  return gr_font;
}

const GRFont* gr_menu_font() {
  return gr_font_menu;
}

PixelFormat gr_pixel_format() {
  return pixel_format;
}

int gr_measure(const GRFont* font, const char* s) {
  if (font == nullptr) {
    return -1;
  }

  return font->char_width * strlen(s);
}

int gr_font_size(const GRFont* font, int* x, int* y) {
  if (font == nullptr) {
    return -1;
  }

  *x = font->char_width;
  *y = font->char_height;
  return 0;
}

// Blends gr_current onto pix value, assumes alpha as most significant byte.
static inline uint32_t pixel_blend_argb(uint8_t alpha, uint32_t pix) {
  if (alpha == 255) return gr_current;
  if (alpha == 0) return pix;
  uint32_t pix_r = pix & 0xff;
  uint32_t pix_g = pix & 0xff00;
  uint32_t pix_b = pix & 0xff0000;
  uint32_t cur_r = gr_current & 0xff;
  uint32_t cur_g = gr_current & 0xff00;
  uint32_t cur_b = gr_current & 0xff0000;

  uint32_t out_r = (pix_r * (255 - alpha) + cur_r * alpha) / 255;
  uint32_t out_g = (pix_g * (255 - alpha) + cur_g * alpha) / 255;
  uint32_t out_b = (pix_b * (255 - alpha) + cur_b * alpha) / 255;

  return (out_r & 0xff) | (out_g & 0xff00) | (out_b & 0xff0000) | (gr_current & 0xff000000);
}

static inline uint32_t pixel_blend_rgba(uint8_t alpha, uint32_t pix) {
  if (alpha == 255) return gr_current;
  if (alpha == 0) return pix;
  uint32_t pix_r = pix & 0xff00;
  uint32_t pix_g = pix & 0xff0000;
  uint32_t pix_b = pix & 0xff000000;
  uint32_t cur_r = gr_current & 0xff00;
  uint32_t cur_g = gr_current & 0xff0000;
  uint32_t cur_b = gr_current & 0xff000000;

  uint32_t out_r = (pix_r * (255 - alpha) + cur_r * alpha) / 255;
  uint32_t out_g = (pix_g * (255 - alpha) + cur_g * alpha) / 255;
  uint32_t out_b = (pix_b * (255 - alpha) + cur_b * alpha) / 255;

  return (gr_current & 0xff) | (out_r & 0xff00) | (out_g & 0xff0000) | (out_b & 0xff000000);
}

static inline uint32_t pixel_blend(uint8_t alpha, uint32_t pix) {
  if (pixel_format == PixelFormat::RGBA) {
    return pixel_blend_rgba(alpha, pix);
  }
  return pixel_blend_argb(alpha, pix);
}

static inline uint32_t get_alphamask() {
  if (pixel_format == PixelFormat::RGBA) {
    return 0x000000ff;
  }
  return 0xff000000;
}

static inline uint8_t get_alpha_shift() {
  if (pixel_format == PixelFormat::RGBA) {
    return 0;
  }
  return 24;
}

static inline uint8_t get_alpha(uint32_t pix) {
  return static_cast<uint8_t>((pix & (gr_current & get_alphamask())) >> get_alpha_shift());
}

// Increments pixel pointer right, with current rotation.
static void incr_x(uint32_t** p, int row_pixels) {
  if (rotation == GRRotation::LEFT) {
    *p = *p - row_pixels;
  } else if (rotation == GRRotation::RIGHT) {
    *p = *p + row_pixels;
  } else if (rotation == GRRotation::DOWN) {
    *p = *p - 1;
  } else {  // GRRotation::NONE
    *p = *p + 1;
  }
}

// Increments pixel pointer down, with current rotation.
static void incr_y(uint32_t** p, int row_pixels) {
  if (rotation == GRRotation::LEFT) {
    *p = *p + 1;
  } else if (rotation == GRRotation::RIGHT) {
    *p = *p - 1;
  } else if (rotation == GRRotation::DOWN) {
    *p = *p - row_pixels;
  } else {  // GRRotation::NONE
    *p = *p + row_pixels;
  }
}

// Returns pixel pointer at given coordinates with rotation adjustment.
static uint32_t* PixelAt(GRSurface* surface, int x, int y, int row_pixels) {
  switch (rotation) {
    case GRRotation::NONE:
      return reinterpret_cast<uint32_t*>(surface->data()) + y * row_pixels + x;
    case GRRotation::RIGHT:
      return reinterpret_cast<uint32_t*>(surface->data()) + x * row_pixels + (surface->width - y);
    case GRRotation::DOWN:
      return reinterpret_cast<uint32_t*>(surface->data()) + (surface->height - 1 - y) * row_pixels +
             (surface->width - 1 - x);
    case GRRotation::LEFT:
      return reinterpret_cast<uint32_t*>(surface->data()) + (surface->height - 1 - x) * row_pixels +
             y;
    default:
      printf("invalid rotation %d", static_cast<int>(rotation));
  }
  return nullptr;
}

static void TextBlend(const uint8_t* src_p, int src_row_bytes, uint32_t* dst_p, int dst_row_pixels,
                      int width, int height) {
  uint8_t alpha_current = get_alpha(gr_current);
  for (int j = 0; j < height; ++j) {
    const uint8_t* sx = src_p;
    uint32_t* px = dst_p;
    for (int i = 0; i < width; ++i, incr_x(&px, dst_row_pixels)) {
      uint8_t a = *sx++;
      if (alpha_current < 255) a = (static_cast<uint32_t>(a) * alpha_current) / 255;

      if (a == 0) continue;

      if (a == 255) {
        *px = gr_current;
      } else {
        *px = pixel_blend(a, *px);
      }
    }
    src_p += src_row_bytes;
    incr_y(&dst_p, dst_row_pixels);
  }
}

void gr_text(const GRFont* font, int x, int y, const char* s, bool bold) {
  if (!font || !font->texture || (gr_current & get_alphamask()) == 0) return;

  if (font->texture->pixel_bytes != 1) {
    printf("gr_text: font has wrong format\n");
    return;
  }

  bold = bold && (font->texture->height != font->char_height);

  x += overscan_offset_x;
  y += overscan_offset_y;

  unsigned char ch;
  while ((ch = *s++)) {
    if (outside(x, y) || outside(x + font->char_width - 1, y + font->char_height - 1)) break;

    if (ch < ' ' || ch > '~') {
      ch = '?';
    }

    int row_pixels = gr_draw->row_bytes / gr_draw->pixel_bytes;
    const uint8_t* src_p = font->texture->data() + ((ch - ' ') * font->char_width) +
                           (bold ? font->char_height * font->texture->row_bytes : 0);
    uint32_t* dst_p = PixelAt(gr_draw, x, y, row_pixels);

    TextBlend(src_p, font->texture->row_bytes, dst_p, row_pixels, font->char_width,
              font->char_height);

    x += font->char_width;
  }
}

void gr_texticon(int x, int y, const GRSurface* icon) {
  if (icon == nullptr) return;

  if (icon->pixel_bytes != 1) {
    printf("gr_texticon: source has wrong format\n");
    return;
  }

  x += overscan_offset_x;
  y += overscan_offset_y;

  if (outside(x, y) || outside(x + icon->width - 1, y + icon->height - 1)) return;

  int row_pixels = gr_draw->row_bytes / gr_draw->pixel_bytes;
  const uint8_t* src_p = icon->data();
  uint32_t* dst_p = PixelAt(gr_draw, x, y, row_pixels);
  TextBlend(src_p, icon->row_bytes, dst_p, row_pixels, icon->width, icon->height);
}

void gr_color(unsigned char r, unsigned char g, unsigned char b, unsigned char a) {
  uint32_t r32 = r, g32 = g, b32 = b, a32 = a;
  if (pixel_format == PixelFormat::ARGB || pixel_format == PixelFormat::BGRA ||
      pixel_format == PixelFormat::BGRX) {
    gr_current = (a32 << 24) | (r32 << 16) | (g32 << 8) | b32;
  } else if (pixel_format == PixelFormat::RGBA) {
    gr_current = (b32 << 24) | (g32 << 16) | (r32 << 8) | a32;
  } else {
    gr_current = (a32 << 24) | (b32 << 16) | (g32 << 8) | r32;
  }
}

void gr_clear() {
  if ((gr_current & 0xff) == ((gr_current >> 8) & 0xff) &&
      (gr_current & 0xff) == ((gr_current >> 16) & 0xff) &&
      (gr_current & 0xff) == ((gr_current >> 24) & 0xff) &&
      gr_draw->row_bytes == gr_draw->width * gr_draw->pixel_bytes) {
    memset(gr_draw->data(), gr_current & 0xff, gr_draw->height * gr_draw->row_bytes);
  } else {
    uint32_t* px = reinterpret_cast<uint32_t*>(gr_draw->data());
    int row_diff = gr_draw->row_bytes / gr_draw->pixel_bytes - gr_draw->width;
    for (int y = 0; y < gr_draw->height; ++y) {
      for (int x = 0; x < gr_draw->width; ++x) {
        *px++ = gr_current;
      }
      px += row_diff;
    }
  }
}

void gr_fill(int x1, int y1, int x2, int y2) {
  x1 += overscan_offset_x;
  y1 += overscan_offset_y;

  x2 += overscan_offset_x;
  y2 += overscan_offset_y;

  if (outside(x1, y1) || outside(x2 - 1, y2 - 1)) return;

  int row_pixels = gr_draw->row_bytes / gr_draw->pixel_bytes;
  uint32_t* p = PixelAt(gr_draw, x1, y1, row_pixels);
  uint8_t alpha = get_alpha(gr_current);

  if (alpha == 0) return;

  const bool opaque = alpha == 255;

  if (opaque && rotation == GRRotation::NONE) {
    const int width = x2 - x1;
    for (int y = y1; y < y2; ++y) {
      std::fill_n(p, width, gr_current);
      p += row_pixels;
    }
    return;
  }

  for (int y = y1; y < y2; ++y) {
    uint32_t* px = p;
    for (int x = x1; x < x2; ++x) {
      *px = opaque ? gr_current : pixel_blend(alpha, *px);
      incr_x(&px, row_pixels);
    }
    incr_y(&p, row_pixels);
  }
}

void gr_blit(const GRSurface* source, int sx, int sy, int w, int h, int dx, int dy) {
  if (source == nullptr) return;

  if (gr_draw->pixel_bytes != source->pixel_bytes) {
    printf("gr_blit: source has wrong format\n");
    return;
  }

  dx += overscan_offset_x;
  dy += overscan_offset_y;

  if (outside(dx, dy) || outside(dx + w - 1, dy + h - 1)) return;

  if (rotation != GRRotation::NONE) {
    int src_row_pixels = source->row_bytes / source->pixel_bytes;
    int row_pixels = gr_draw->row_bytes / gr_draw->pixel_bytes;
    const uint32_t* src_py =
        reinterpret_cast<const uint32_t*>(source->data()) + sy * source->row_bytes / 4 + sx;
    uint32_t* dst_py = PixelAt(gr_draw, dx, dy, row_pixels);

    for (int y = 0; y < h; y += 1) {
      const uint32_t* src_px = src_py;
      uint32_t* dst_px = dst_py;
      for (int x = 0; x < w; x += 1) {
        *dst_px = *src_px++;
        incr_x(&dst_px, row_pixels);
      }
      src_py += src_row_pixels;
      incr_y(&dst_py, row_pixels);
    }
  } else {
    const uint8_t* src_p = source->data() + sy * source->row_bytes + sx * source->pixel_bytes;
    uint8_t* dst_p = gr_draw->data() + dy * gr_draw->row_bytes + dx * gr_draw->pixel_bytes;

    for (int i = 0; i < h; ++i) {
      memcpy(dst_p, src_p, w * source->pixel_bytes);
      src_p += source->row_bytes;
      dst_p += gr_draw->row_bytes;
    }
  }
}

unsigned int gr_get_width(const GRSurface* surface) {
  if (surface == nullptr) {
    return 0;
  }
  return surface->width;
}

unsigned int gr_get_height(const GRSurface* surface) {
  if (surface == nullptr) {
    return 0;
  }
  return surface->height;
}

int gr_init_font(const char* name, GRFont** dest) {
  GRFont* font = static_cast<GRFont*>(calloc(1, sizeof(*gr_font)));
  if (font == nullptr) {
    return -1;
  }

  int res = res_create_alpha_surface(name, &(font->texture));
  if (res < 0) {
    free(font);
    return res;
  }

  // The font image should be a 96x2 array of character images.  The
  // columns are the printable ASCII characters 0x20 - 0x7f.  The
  // top row is regular text; the bottom row is bold.
  font->char_width = font->texture->width / 96;
  font->char_height = font->texture->height / 2;

  *dest = font;

  return 0;
}

// Device tests: touch /tmp/screenshot.req and the next frame is written to
// /tmp/screenshot.raw ("P7RAW W H ROW_BYTES PIXEL_BYTES FORMAT\n" then the rows).
// Capture files: 0644 whatever the umask (recovery runs with umask 0).
static FILE* create_0644(const char* path) {
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
  if (fd < 0) return nullptr;
  fchmod(fd, 0644);
  FILE* f = fdopen(fd, "w");
  if (!f) close(fd);
  return f;
}

// Closes |f| and publishes |part| as |path| only when every write and the close
// succeeded; a short file (/tmp full) is removed, never renamed as complete.
static bool publish(FILE* f, bool ok, const std::string& part, const std::string& path) {
  ok = !ferror(f) && ok;
  ok = fclose(f) == 0 && ok;
  if (ok && rename(part.c_str(), path.c_str()) == 0) return true;
  unlink(part.c_str());
  return false;
}

static void maybe_dump_frame() {
  if (access("/tmp/screenshot.req", F_OK) != 0 || !gr_draw) return;
  unlink("/tmp/screenshot.req");
  FILE* f = create_0644("/tmp/screenshot.raw.part");
  if (!f) return;
  fprintf(f, "MINUIRAW %zu %zu %zu %zu %d\n", gr_draw->width, gr_draw->height, gr_draw->row_bytes,
          gr_draw->pixel_bytes, static_cast<int>(pixel_format));
  const size_t bytes = gr_draw->row_bytes * gr_draw->height;
  const bool ok = fwrite(gr_draw->data(), 1, bytes, f) == bytes;
  publish(f, ok, "/tmp/screenshot.raw.part", "/tmp/screenshot.raw");
}

// Flip capture (flip_capture.h): the draw path only copies into a ring slot;
// a writer thread saves the files. A full ring drops the frame (counted), it never waits.
namespace {
struct FlipRec {
  std::mutex mu;
  std::condition_variable cv;
  flip_capture::Plan plan;
  std::vector<std::vector<uint8_t>> ring;  // staged rows (flip_capture::Stage)
  std::vector<uint8_t> out;                 // one converted frame (writer only)
  int pb = 4, fmt = 0;
  std::vector<long long> t_us, cost_us;
  std::vector<int> seq;
  int head = 0, tail = 0;  // slots filled (head) and written (tail), ever increasing
  int taken = 0, dropped = 0;
  bool armed = false, writer = false;
};
FlipRec flip_rec;

long long now_us() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000000LL + ts.tv_nsec / 1000;
}

void flips_write_text(const char* name, const std::string& text) {
  std::string path = std::string(flip_capture::kDir) + "/" + name;
  FILE* f = create_0644((path + ".part").c_str());
  if (!f) return;
  const bool ok = fputs(text.c_str(), f) >= 0;
  publish(f, ok, path + ".part", path);
}

// All of |n| bytes to |fd| (a FIFO: the PC may read slowly; only this thread waits).
bool write_all(int fd, const void* data, size_t n) {
  const char* p = static_cast<const char*>(data);
  while (n) {
    ssize_t w = write(fd, p, n);
    if (w < 0 && errno == EINTR) continue;
    if (w <= 0) return false;
    p += w, n -= static_cast<size_t>(w);
  }
  return true;
}

void flips_writer(int stream_fd) {
  FlipRec& r = flip_rec;
  if (stream_fd >= 0) {
    // A reader that went away gives EPIPE here, never a SIGPIPE that kills the recovery.
    sigset_t s;
    sigemptyset(&s);
    sigaddset(&s, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &s, nullptr);
  }
  FILE* index = stream_fd >= 0 ? nullptr : create_0644((std::string(flip_capture::kDir) + "/index.txt").c_str());
  int failed = (index || stream_fd >= 0) ? 0 : 1;  // frames (or the index) not saved whole
  bool broken = false;                             // the stream reader went away
  std::unique_lock<std::mutex> lk(r.mu);
  for (;;) {
    r.cv.wait(lk, [&] { return r.tail < r.head || !r.armed; });
    if (r.tail == r.head && !r.armed) break;
    int slot = r.tail % flip_capture::kRing;
    int seq = r.seq[slot];
    long long t = r.t_us[slot], c = r.cost_us[slot];
    lk.unlock();
    if (stream_fd >= 0) {
      if (!broken) {
        std::string h = flip_capture::Header(r.plan);
        flip_capture::Convert(r.plan, r.ring[slot].data(), r.pb, r.fmt, r.out.data());
        std::string rec = flip_capture::Record(seq, t, c, h.size() + r.plan.frame_bytes) + h;
        broken = !write_all(stream_fd, rec.data(), rec.size()) ||
                 !write_all(stream_fd, r.out.data(), r.plan.frame_bytes);
      }
      if (broken) ++failed;
      lk.lock();
      r.tail++;
      continue;
    }
    char name[64];
    snprintf(name, sizeof(name), "%s/%04d.raw", flip_capture::kDir, seq);
    std::string part = std::string(name) + ".part";
    bool saved = false;
    if (FILE* f = create_0644(part.c_str())) {
      std::string h = flip_capture::Header(r.plan);
      bool ok = fwrite(h.data(), 1, h.size(), f) == h.size();
      flip_capture::Convert(r.plan, r.ring[slot].data(), r.pb, r.fmt, r.out.data());
      ok = fwrite(r.out.data(), 1, r.plan.frame_bytes, f) == r.plan.frame_bytes && ok;
      saved = publish(f, ok, part, name);
    }
    if (!saved) ++failed;
    if (index && (fprintf(index, "%04d %lld %lld\n", seq, t, c) < 0 || fflush(index) != 0)) ++failed;
    lk.lock();
    r.tail++;
  }
  if (index && fclose(index) != 0) ++failed;
  const std::string done = "captured " + std::to_string(r.taken) + " dropped " + std::to_string(r.dropped) +
                           (failed ? " failed " + std::to_string(failed) : "") + "\n";
  if (stream_fd >= 0) {
    if (!broken) write_all(stream_fd, ("END " + done).data(), done.size() + 4);
    close(stream_fd);
  }
  flips_write_text("done", done);
  r.ring.clear();
  r.ring.shrink_to_fit();
  r.out.clear();
  r.out.shrink_to_fit();
  r.writer = false;
}

void flips_arm() {
  // Every frame comes here: no request, no lock.
  if (access(flip_capture::kRequest, F_OK) != 0) return;
  FlipRec& r = flip_rec;
  {
    // One capture at a time. A request made while the last writer is still
    // finishing (it writes done before it lets go) stays for a later frame.
    std::lock_guard<std::mutex> lk(r.mu);
    if (r.armed || r.writer) return;
  }
  FILE* f = fopen(flip_capture::kRequest, "re");
  if (!f) return;
  char buf[256] = {};
  fread(buf, 1, sizeof(buf) - 1, f);
  fclose(f);
  unlink(flip_capture::kRequest);
  mkdir(flip_capture::kDir, 0755);
  if (DIR* d = opendir(flip_capture::kDir)) {  // a fresh ring
    while (dirent* e = readdir(d))
      if (e->d_name[0] != '.') unlinkat(dirfd(d), e->d_name, 0);
    closedir(d);
  }
  flip_capture::Plan plan;
  std::string err = flip_capture::Parse(buf, gr_draw->width, gr_draw->height, &plan);
  struct statvfs vfs;
  if (err.empty())
    err = statvfs("/tmp", &vfs) != 0 ? "statvfs /tmp failed"
                                     : flip_capture::Fits(plan, static_cast<uint64_t>(vfs.f_bavail) * vfs.f_frsize);
  int stream_fd = -1;
  if (err.empty() && !plan.stream.empty()) {
    // Non-blocking open: ENXIO when nobody reads the FIFO (never wait on the draw path).
    struct stat st;
    stream_fd = lstat(plan.stream.c_str(), &st) == 0 && S_ISFIFO(st.st_mode)
                    ? open(plan.stream.c_str(), O_WRONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW)
                    : -1;
    if (stream_fd < 0) {
      err = "stream " + plan.stream + ": not a FIFO with a reader";
    } else {
      fcntl(stream_fd, F_SETFL, fcntl(stream_fd, F_GETFL) & ~O_NONBLOCK);  // the writer thread may wait
    }
  }
  if (!err.empty()) {
    flips_write_text("error", err + "\n");
    return;
  }
  std::lock_guard<std::mutex> lk(r.mu);
  r.plan = plan;
  r.pb = gr_draw->pixel_bytes;
  r.fmt = static_cast<int>(pixel_format);
  r.ring.assign(flip_capture::kRing, std::vector<uint8_t>(flip_capture::StageBytes(plan, r.pb)));
  r.out.assign(plan.frame_bytes, 0);
  r.t_us.assign(flip_capture::kRing, 0);
  r.cost_us.assign(flip_capture::kRing, 0);
  r.seq.assign(flip_capture::kRing, 0);
  r.head = r.tail = r.taken = r.dropped = 0;
  r.armed = r.writer = true;
  std::thread(flips_writer, stream_fd).detach();
}

void maybe_capture_flip() {
  FlipRec& r = flip_rec;
  if (!gr_draw) return;
  if (!r.armed) {
    if (access(flip_capture::kRequest, F_OK) != 0) return;
    flips_arm();
    if (!r.armed) return;
  }
  long long t0 = now_us();
  std::unique_lock<std::mutex> lk(r.mu);
  int seq = r.taken++;
  if (r.head - r.tail >= flip_capture::kRing) {
    r.dropped++;
  } else {
    int slot = r.head % flip_capture::kRing;
    lk.unlock();  // the writer never touches slots at or past head
    flip_capture::Stage(r.plan, gr_draw->data(), gr_draw->row_bytes, r.pb, r.ring[slot].data());
    lk.lock();
    r.seq[slot] = seq;
    r.t_us[slot] = t0;
    r.cost_us[slot] = now_us() - t0;
    r.head++;
  }
  if (r.taken >= r.plan.n) r.armed = false;
  lk.unlock();
  r.cv.notify_one();
}
}  // namespace

void gr_save_frame(std::unique_ptr<GRSurface>* dst) {
  if (!gr_draw || !dst) return;
  if (!*dst || (*dst)->row_bytes != gr_draw->row_bytes || (*dst)->height != gr_draw->height) {
    *dst = GRSurface::Create(gr_draw->width, gr_draw->height, gr_draw->row_bytes, gr_draw->pixel_bytes);
    if (!*dst) return;
  }
  memcpy((*dst)->data(), gr_draw->data(), gr_draw->row_bytes * gr_draw->height);
}

bool gr_restore_frame(const GRSurface* src) {
  if (!gr_draw || !src || src->row_bytes != gr_draw->row_bytes || src->height != gr_draw->height) return false;
  memcpy(gr_draw->data(), src->data(), gr_draw->row_bytes * gr_draw->height);
  return true;
}

bool gr_restore_rows(const GRSurface* src, int y0, int y1) {
  if (!gr_draw || !src || src->row_bytes != gr_draw->row_bytes || src->height != gr_draw->height) return false;
  y0 = std::clamp(y0, 0, static_cast<int>(gr_draw->height));
  y1 = std::clamp(y1, y0, static_cast<int>(gr_draw->height));
  memcpy(gr_draw->data() + y0 * gr_draw->row_bytes, src->data() + y0 * src->row_bytes,
         static_cast<size_t>(y1 - y0) * gr_draw->row_bytes);
  return true;
}

const GRSurface* gr_draw_surface() {
  if (!gr_draw || rotation != GRRotation::NONE || gr_draw->pixel_bytes != 4 || overscan_offset_x || overscan_offset_y)
    return nullptr;
  return gr_draw;
}

void gr_flip() {
  maybe_dump_frame();
  maybe_capture_flip();
  gr_draw = gr_backend->Flip();
}

std::unique_ptr<MinuiBackend> create_backend(GraphicsBackend backend) {
  switch (backend) {
    case GraphicsBackend::DRM:
#ifdef TARGET_RECOVERY_USES_QTI_DRM
      return std::make_unique<MinuiBackendDrmQti>();
#else
      return std::make_unique<MinuiBackendDrm>();
#endif
    case GraphicsBackend::FBDEV:
      return std::make_unique<MinuiBackendFbdev>();
    default:
      return nullptr;
  }
}

int gr_init() {
  return gr_init(default_backends);
}

int gr_init(std::initializer_list<GraphicsBackend> backends) {
  // pixel_format needs to be set before loading any resources or initializing backends.
  std::string format = android::base::GetProperty("ro.minui.pixel_format", "");
  if (format == "ABGR_8888") {
    pixel_format = PixelFormat::ABGR;
  } else if (format == "RGBX_8888") {
    pixel_format = PixelFormat::RGBX;
  } else if (format == "ARGB_8888") {
    pixel_format = PixelFormat::ARGB;
  } else if (format == "BGRA_8888") {
    pixel_format = PixelFormat::BGRA;
  } else if (format == "RGBA_8888") {
    pixel_format = PixelFormat::RGBA;
  } else if (format == "BGRX_8888") {
    pixel_format = PixelFormat::BGRX;
  } else {
    pixel_format = PixelFormat::UNKNOWN;
  }

  int ret = gr_init_font("font", &gr_font);
  if (ret != 0) {
    printf("Failed to init font: %d, continuing graphic backend initialization without font file\n",
           ret);
  }
  ret = gr_init_font("font_menu", &gr_font_menu);
  if (ret != 0) {
    printf("Failed to init menu font: %d. Falling back to system font\n", ret);
    gr_font_menu = gr_font;
  }

  std::unique_ptr<MinuiBackend> minui_backend;
  for (GraphicsBackend backend : backends) {
    minui_backend = create_backend(backend);
    if (!minui_backend) {
      printf("gr_init: minui_backend %d is a nullptr\n", backend);
      continue;
    }
    gr_draw = minui_backend->Init();
    if (gr_draw) break;
  }

  if (!gr_draw) {
    return -1;
  }

  gr_backend = minui_backend.release();

  int overscan_percent = android::base::GetIntProperty("ro.minui.overscan_percent", 0);
  overscan_offset_x = gr_draw->width * overscan_percent / 100;
  overscan_offset_y = gr_draw->height * overscan_percent / 100;

  bool no_initial_modset_flush =
      android::base::GetBoolProperty("ro.minui.no_initial_modset_flush", false);

  if (!no_initial_modset_flush) {
    gr_flip();
    gr_flip();
    if (!gr_draw) {
      printf("gr_init: gr_draw becomes nullptr after gr_flip\n");
      return -1;
    }
  }

  std::string rotation_str =
      android::base::GetProperty("ro.minui.default_rotation", "ROTATION_NONE");
  if (rotation_str == "ROTATION_RIGHT") {
    gr_rotate(GRRotation::RIGHT);
  } else if (rotation_str == "ROTATION_DOWN") {
    gr_rotate(GRRotation::DOWN);
  } else if (rotation_str == "ROTATION_LEFT") {
    gr_rotate(GRRotation::LEFT);
  } else {  // "ROTATION_NONE" or unknown string
    gr_rotate(GRRotation::NONE);
  }

  std::string touch_rotation_str =
      android::base::GetProperty("ro.minui.default_touch_rotation", "ROTATION_NONE");
  if (touch_rotation_str == "ROTATION_RIGHT") {
    gr_rotate_touch(GRRotation::RIGHT);
  } else if (touch_rotation_str == "ROTATION_DOWN") {
    gr_rotate_touch(GRRotation::DOWN);
  } else if (touch_rotation_str == "ROTATION_LEFT") {
    gr_rotate_touch(GRRotation::LEFT);
  } else {  // "ROTATION_NONE" or unknown string
    gr_rotate_touch(GRRotation::NONE);
  }

  if (gr_draw->pixel_bytes != 4) {
    printf("gr_init: Only 4-byte pixel formats supported\n");
  }

  return 0;
}

void gr_exit() {
  delete gr_backend;
  gr_backend = nullptr;

  delete gr_font;
  gr_font = nullptr;
}

int gr_fb_width() {
  return (rotation == GRRotation::LEFT || rotation == GRRotation::RIGHT)
             ? gr_draw->height - 2 * overscan_offset_y
             : gr_draw->width - 2 * overscan_offset_x;
}

int gr_fb_height() {
  return (rotation == GRRotation::LEFT || rotation == GRRotation::RIGHT)
             ? gr_draw->width - 2 * overscan_offset_x
             : gr_draw->height - 2 * overscan_offset_y;
}

int gr_fb_width_real() {
  return (rotation == GRRotation::LEFT || rotation == GRRotation::RIGHT) ? gr_draw->height
                                                                         : gr_draw->width;
}

int gr_fb_height_real() {
  return (rotation == GRRotation::LEFT || rotation == GRRotation::RIGHT) ? gr_draw->width
                                                                         : gr_draw->height;
}

int gr_overscan_offset_x() {
  return overscan_offset_x;
}

int gr_overscan_offset_y() {
  return overscan_offset_y;
}

GRRotation gr_touch_rotation() {
  return touch_rotation;
}

void gr_fb_blank(bool blank) {
  gr_backend->Blank(blank);
}

void gr_fb_blank(bool blank, int index) {
  gr_backend->Blank(blank, static_cast<MinuiBackend::DrmConnector>(index));
}

void gr_rotate(GRRotation rot) {
  rotation = rot;
}

GRRotation gr_get_rotation() {
  return rotation;
}

void gr_rotate_touch(GRRotation rot) {
  touch_rotation = rot;
}

bool gr_has_multiple_connectors() {
  return gr_backend->HasMultipleConnectors();
}
