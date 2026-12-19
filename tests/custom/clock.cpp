// The phone's time and zone in recovery (clock_fix.h), from real file bytes:
// ats_2 and the two timezone records of persistent_properties, pulled from a
// lab phone (One UI 9) together with its rtc0 since_epoch and `date +%s`.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <string>
#include <sys/stat.h>

#include "recovery_ui/custom_settings.h"

static std::string Hex(const char* h) {
  std::string out;
  for (; h[0] && h[1]; h += 2) out += static_cast<char>(std::stoi(std::string(h, 2), nullptr, 16));
  return out;
}
static void Put(const std::string& path, const std::string& bytes) {
  for (size_t s = path.find('/', 1); s != std::string::npos; s = path.find('/', s + 1)) mkdir(path.substr(0, s).c_str(), 0755);
  FILE* f = fopen(path.c_str(), "we");
  assert(f && fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size());
  fclose(f);
}

// Real bytes of /data/vendor/time/ats_2; the phone read rtc0 7260280 and date +%s 1797706810.
static const char* kAts2 = "91fceddea0010000";
constexpr int64_t kRtc = 7260280, kDate = 1797706810;
// The stale ats_12 of the same phone: never the system clock's base.
static const char* kAts12 = "2ec63b3475010000";
// The two real records that name the zone (the rest of the file is left out).
static const char* kProps =
    "0a260a14706572736973742e7379732e74696d657a6f6e65120e4575726f70652f54616c6c696e6e"
    "0a260a1f706572736973742e7379732e74696d657a6f6e655f636f6e666964656e63651203313030";

int main() {
  using namespace clock_fix;
  int64_t ms = 0;
  assert(ParseAts(Hex(kAts2), &ms) && ms == 1790446533777);
  assert(llabs(RealTime(kRtc, ms) - kDate) <= 10);
  assert(!ParseAts(Hex("91fcedde"), &ms) && !ParseAts("", &ms));
  // The zone: exact name, not its _confidence neighbour.
  const std::string props = Hex(kProps);
  assert(PersistentProp(props, "persist.sys.timezone") == "Europe/Tallinn");
  assert(PersistentProp(props, "persist.sys.timezone_confidence") == "100");
  assert(PersistentProp(props, "persist.sys.time") == "");
  assert(PersistentProp(props.substr(0, 20), "persist.sys.timezone") == "");  // cut file
  assert(std::string(PosixFor("Europe/Tallinn")) == "EET-2EEST,M3.5.0/3,M10.5.0/4");
  assert(!PosixFor("Mars/Olympus"));

  char tmpl[] = "/tmp/clockXXXXXX";
  const std::string root = mkdtemp(tmpl);
  mkdir((root + "/cache").c_str(), 0755);  // /cache mounted
  int64_t set_to = 0;
  auto setter = [&](int64_t t) { set_to = t; return true; };
  Known() = State{};
  Known().time_ok = false, Known().posix.clear(), Known().zone.clear();

  // Nothing readable: no time set, the clock stays hidden.
  Report r = Sync(root, setter);
  assert(!r.time_set && set_to == 0 && !Known().time_ok && Known().posix.empty());
  assert(!custom_settings::ClockKnown(custom_settings::kPhoneZone));

  // RTC only, stale ats_12 present: still nothing (only ats_2/ats_1 count).
  Put(root + "/sys/class/rtc/rtc0/since_epoch", std::to_string(kRtc) + "\n");
  Put(root + "/data/vendor/time/ats_12", Hex(kAts12));
  r = Sync(root, setter);
  assert(!r.time_set && !Known().time_ok);

  // /data mounted (device-encrypted storage open): the real time and zone.
  Put(root + "/data/vendor/time/ats_2", Hex(kAts2));
  Put(root + "/data/property/persistent_properties", props);
  r = Sync(root, setter);
  assert(r.time_set && llabs(set_to - kDate) <= 10 && Known().time_ok && r.time_src == "/data/vendor/time/ats_2");
  assert(Known().zone == "Europe/Tallinn" && r.zone_src == "persistent_properties");
  assert(custom_settings::ClockKnown(custom_settings::kPhoneZone));
  // Both copied to /cache for the next start.
  std::string c;
  assert(ReadSmall(root + kCacheOffset, &c) && c == "1790446533777\n");
  assert(ReadSmall(root + kCacheZone, &c) && c == "Europe/Tallinn\n");
  // The status bar's text: 2026-12-19 18:58 UTC shows as 20:58 in Tallinn.
  setenv("TZ", custom_settings::ZoneTz(custom_settings::kPhoneZone), 1);
  tzset();
  time_t t = static_cast<time_t>(set_to);
  tm l{};
  localtime_r(&t, &l);
  char hm[8];
  strftime(hm, sizeof(hm), "%H:%M", &l);
  assert(std::string(hm) == "20:58" || std::string(hm) == "20:59" || std::string(hm) == "21:00");

  // Next start, /data locked or not mounted yet: the /cache copies.
  Known() = State{};
  Known().time_ok = false, Known().posix.clear(), Known().zone.clear();
  set_to = 0;
  for (const char* f : {"/data/vendor/time/ats_2", "/data/vendor/time/ats_12", "/data/property/persistent_properties"})
    unlink((root + f).c_str());
  r = Sync(root, setter);
  assert(r.time_set && llabs(set_to - kDate) <= 10 && r.time_src == kCacheOffset && Known().zone == "Europe/Tallinn");

  // An offset that gives an impossible date is not used (RTC reset, junk file).
  Known() = State{};
  Known().time_ok = false;
  set_to = 0;
  Put(root + "/data/vendor/time/ats_2", Hex("0000000000000000"));
  unlink((root + kCacheOffset).c_str());
  r = Sync(root, setter);
  assert(!r.time_set && set_to == 0 && !Known().time_ok && !r.error.empty());

  // settimeofday refused (SELinux, no CAP_SYS_TIME): the clock stays hidden.
  Put(root + "/data/vendor/time/ats_2", Hex(kAts2));
  r = Sync(root, [](int64_t) { errno = EPERM; return false; });
  assert(!r.time_set && !Known().time_ok && r.error.find("settimeofday") == 0);

  // A picked zone needs only the time; Phone needs the phone's zone too.
  Known().time_ok = true, Known().posix.clear();
  assert(custom_settings::ClockKnown("Tallinn") && !custom_settings::ClockKnown(custom_settings::kPhoneZone));

  // Old settings files wrote the default zone=UTC: they follow the phone now.
  using custom_settings::Parse;
  assert(Parse("zone=UTC\n").zone == custom_settings::kPhoneZone);
  assert(Parse("zone_v=2\nzone=UTC\n").zone == "UTC");
  assert(Parse("zone=Tallinn\n").zone == "Tallinn");
  custom_settings::Settings u;
  u.zone = "UTC";
  assert(Parse(custom_settings::Serialize(u)).zone == "UTC");

  std::string cmd = "rm -rf " + root;
  assert(system(cmd.c_str()) == 0);
  return 0;
}
