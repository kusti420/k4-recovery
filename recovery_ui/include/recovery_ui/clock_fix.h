#pragma once
// The phone's real time and zone in recovery.
//
// The Qualcomm RTC counts from an arbitrary epoch; Android's time daemon keeps
// the offset to real time in /data/vendor/time/ats_2 (8 bytes, little-endian
// milliseconds): real = rtc0 since_epoch + offset / 1000. The zone is
// persist.sys.timezone in /data/property/persistent_properties (protobuf).
// Both live in device-encrypted storage, so they are readable once
// datadecrypt has mounted /data, even while user 0 is still locked.
// Both are copied to /cache/recovery so the next start knows them before /data.
// Until the time and (for the "Phone" zone) the zone are known, the status bar
// shows no clock rather than a wrong one.
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>

namespace clock_fix {

struct TzName { const char* iana; const char* posix; };
constexpr TzName kTzTable[] = {
#include "recovery_ui/tz_table.inc"
};

// POSIX rule for an IANA zone id, nullptr when unknown.
inline const char* PosixFor(const std::string& iana) {
  for (const auto& z : kTzTable)
    if (iana == z.iana) return z.posix;
  return nullptr;
}

inline bool ReadSmall(const std::string& path, std::string* out, size_t max = 65536) {
  int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0) return false;
  out->clear();
  char buf[4096];
  ssize_t n;
  while ((n = read(fd, buf, sizeof(buf))) > 0 && out->size() < max) out->append(buf, n);
  close(fd);
  return n == 0;
}

// An ats file: exactly 8 bytes, little-endian signed milliseconds.
inline bool ParseAts(const std::string& bytes, int64_t* ms) {
  if (bytes.size() != 8) return false;
  uint64_t v = 0;
  for (int i = 7; i >= 0; --i) v = (v << 8) | static_cast<uint8_t>(bytes[i]);
  *ms = static_cast<int64_t>(v);
  return true;
}

// 2024-01-01 .. 2100-01-01: anything else is a wrong offset or a reset RTC.
inline bool Plausible(int64_t t) { return t >= 1704067200 && t < 4102444800; }

inline int64_t RealTime(int64_t rtc_sec, int64_t ats_ms) { return rtc_sec + ats_ms / 1000; }

// Oldest first is wrong: ats_2 is the system clock base, ats_1 its twin. Other
// ats_N files belong to other time bases and hold stale values.
constexpr const char* kAtsFiles[] = {"/data/vendor/time/ats_2", "/data/vendor/time/ats_1",
                                     "/data/time/ats_2", "/data/system/time/ats_2"};

inline bool ReadAts(const std::string& root, int64_t* ms, std::string* src) {
  for (const char* f : kAtsFiles) {
    std::string b;
    if (ReadSmall(root + f, &b, 64) && ParseAts(b, ms)) {
      *src = f;
      return true;
    }
  }
  return false;
}

inline bool ReadRtc(const std::string& root, int64_t* sec) {
  std::string s;
  if (!ReadSmall(root + "/sys/class/rtc/rtc0/since_epoch", &s, 64) || s.empty()) return false;
  char* end = nullptr;
  long long v = strtoll(s.c_str(), &end, 10);
  if (end == s.c_str() || v < 0) return false;
  *sec = v;
  return true;
}

// Protobuf varint; false at the end of the buffer or past 10 bytes.
inline bool Varint(const std::string& b, size_t* p, uint64_t* v) {
  *v = 0;
  for (int shift = 0; shift < 70 && *p < b.size(); shift += 7) {
    const uint8_t c = static_cast<uint8_t>(b[(*p)++]);
    *v |= static_cast<uint64_t>(c & 0x7f) << shift;
    if (!(c & 0x80)) return true;
  }
  return false;
}

// Walks one message; calls f(field, bytes) for every length-delimited field.
template <typename F>
inline bool Fields(const std::string& b, F f) {
  size_t p = 0;
  while (p < b.size()) {
    uint64_t key, v;
    if (!Varint(b, &p, &key)) return false;
    switch (key & 7) {
      case 0: if (!Varint(b, &p, &v)) return false; break;
      case 1: p += 8; break;
      case 5: p += 4; break;
      case 2:
        if (!Varint(b, &p, &v) || v > b.size() - p) return false;
        f(key >> 3, b.substr(p, v));
        p += v;
        break;
      default: return false;
    }
    if (p > b.size()) return false;
  }
  return true;
}

// persistent_properties: PersistentProperties { repeated Record properties = 1; }
// Record { string name = 1; string value = 2; }. Empty when not found.
inline std::string PersistentProp(const std::string& file, const std::string& name) {
  std::string found;
  Fields(file, [&](uint64_t field, const std::string& rec) {
    if (field != 1) return;
    std::string n, v;
    bool has_v = false;
    Fields(rec, [&](uint64_t f, const std::string& s) {
      if (f == 1) n = s;
      if (f == 2) v = s, has_v = true;
    });
    if (n == name && has_v) found = v;
  });
  return found;
}

// What is known. Host builds are trusted (the renders keep their clock).
struct State {
#ifdef __ANDROID__
  bool time_ok = false;
  std::string zone;   // IANA id, empty when unknown
  std::string posix;  // its rule
#else
  bool time_ok = true;
  std::string zone = "Etc/UTC";
  std::string posix = "UTC0";
#endif
  std::string time_src;
};
inline State& Known() { static State s; return s; }
inline std::mutex& Mu() { static std::mutex m; return m; }

constexpr const char* kCacheOffset = "/cache/recovery/clock_offset";
constexpr const char* kCacheZone = "/cache/recovery/timezone";

inline bool WriteSmall(const std::string& path, const std::string& text) {
  const size_t slash = path.rfind('/');
  if (slash != std::string::npos && slash > 0) mkdir(path.substr(0, slash).c_str(), 0770);  // /cache/recovery
  const std::string tmp = path + ".tmp";
  int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0640);
  if (fd < 0) return false;
  const bool ok = write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size()) && fsync(fd) == 0;
  close(fd);
  if (!ok || rename(tmp.c_str(), path.c_str()) != 0) {
    unlink(tmp.c_str());
    return false;
  }
  return true;
}

// Result of one Sync, for the log.
struct Report {
  bool time_set = false;
  int64_t before = 0, after = 0;
  std::string time_src, zone_src, error;
};

// Reads what is available under |root| ("" on the phone) and, when |set| is
// true, sets the system clock. Safe to call again (after every /data mount):
// /data beats the /cache copy, which is refreshed from it.
template <typename SetTime>
inline Report Sync(const std::string& root, SetTime set_time) {
  std::lock_guard<std::mutex> lg(Mu());
  Report r;
  State& k = Known();
  int64_t rtc = 0, ms = 0;
  std::string src, cached;
  const bool have_rtc = ReadRtc(root, &rtc);
  if (!have_rtc) r.error = "rtc0 unreadable";
  bool have = ReadAts(root, &ms, &src);
  if (have && have_rtc && Plausible(RealTime(rtc, ms))) {
    char line[32];
    snprintf(line, sizeof(line), "%lld\n", static_cast<long long>(ms));
    if (!ReadSmall(root + kCacheOffset, &cached, 64) || cached != line) WriteSmall(root + kCacheOffset, line);
  } else if (ReadSmall(root + kCacheOffset, &cached, 64)) {
    char* end = nullptr;
    const long long v = strtoll(cached.c_str(), &end, 10);
    have = end != cached.c_str();
    ms = v;
    src = kCacheOffset;
  }
  if (have && have_rtc && Plausible(RealTime(rtc, ms))) {
    r.before = time(nullptr);
    r.after = RealTime(rtc, ms);
    // A second off is not worth a jump; anything more is set.
    if (llabs(static_cast<long long>(r.after - r.before)) > 1) {
      if (set_time(r.after)) r.time_set = true;
      else r.error = std::string("settimeofday: ") + strerror(errno);
    }
    k.time_ok = r.error.empty();
    k.time_src = r.time_src = src;
  } else if (have && have_rtc) {
    r.error = "offset from " + src + " gives an impossible date";
  }

  std::string props, zone, zsrc;
  if (ReadSmall(root + "/data/property/persistent_properties", &props, 1 << 20)) {
    zone = PersistentProp(props, "persist.sys.timezone");
    if (!zone.empty()) zsrc = "persistent_properties";
  }
  std::string cz;
  if (!zone.empty() && PosixFor(zone)) {
    if (!ReadSmall(root + kCacheZone, &cz, 128) || cz != zone + "\n") WriteSmall(root + kCacheZone, zone + "\n");
  } else if (ReadSmall(root + kCacheZone, &cz, 128) && !cz.empty()) {
    if (cz.back() == '\n') cz.pop_back();
    zone = cz, zsrc = kCacheZone;
  }
  if (const char* p = zone.empty() ? nullptr : PosixFor(zone)) {
    k.zone = zone, k.posix = p;
    r.zone_src = zsrc;
  }
  return r;
}

inline Report Sync(const std::string& root = "") {
  return Sync(root, [](int64_t t) {
    timeval tv{static_cast<time_t>(t), 0};
    return settimeofday(&tv, nullptr) == 0;
  });
}

}  // namespace clock_fix
