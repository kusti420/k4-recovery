/*
 * datadecrypt: unlock and mount /data in recovery on Samsung sm7325 (a52sxq).
 *
 * Layers, each reported on stdout as "step: ..." lines:
 *   1. metadata encryption: key from /metadata/vold/metadata_encryption/key,
 *      unwrapped by the Samsung Keymaster 4 TA, dm-default-key "userdata",
 *      f2fs mounted on /data (read-write, read-only as fallback; never formats).
 *   2. FBE device keys: system DE (/data/unencrypted/key) and user 0 DE.
 *   3. FBE user 0 CE: synthetic password protector without a credential
 *      ("default-password" + secdiscardable), the protector key from the
 *      keystore2 database, unwrapped by Keymaster; then the CE key.
 *
 * Keymaster runs in-process through the vendor libskeymaster4device.so, with
 * qseecomd started as a child for the TA listeners. Keys are never upgraded,
 * generated or deleted, and no file under /metadata or /data is written.
 *
 * Exit: 0 /data mounted and user 0 unlocked, 3 mounted but user 0 needs a
 * credential (or CE failed), 1 /data not mounted.
 */

#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <linux/fscrypt.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/system_properties.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include <android-base/file.h>
#include <android-base/properties.h>
#include <android-base/strings.h>
#include <android/hardware/keymaster/4.0/IKeymasterDevice.h>
#include <hardware/gatekeeper.h>
#include <hardware/hardware.h>
#include <libdm/dm.h>

#include "lskf.h"
#include "qsee_node.h"
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/sha.h>
#include <android/log.h>

using android::sp;
using android::hardware::hidl_vec;
using namespace android::hardware::keymaster::V4_0;

static void say(const std::string& s) {
  printf("%s\n", s.c_str());
  fflush(stdout);
}

// ---------------------------------------------------------------------------
// Property interposition: the Samsung keymaster helper reports
// ro.build.version.release / security_patch to the TA. They must be the
// installed system's values, as on the phone's own boot (TWRP does the same
// with resetprop). This executable exports these two symbols, so the vendor
// libraries' calls land here.
static std::map<std::string, std::string> g_props;

static int real_prop_get(const char* name, char* value) {
  value[0] = 0;
  const prop_info* pi = __system_property_find(name);
  if (!pi) return 0;
  __system_property_read_callback(
      pi,
      [](void* cookie, const char*, const char* v, uint32_t) {
        strlcpy(static_cast<char*>(cookie), v, PROP_VALUE_MAX);
      },
      value);
  return strlen(value);
}

extern "C" int __system_property_get(const char* name, char* value) {
  auto it = g_props.find(name);
  if (it != g_props.end()) {
    strlcpy(value, it->second.c_str(), PROP_VALUE_MAX);
    return strlen(value);
  }
  return real_prop_get(name, value);
}

extern "C" int property_get(const char* key, char* value, const char* default_value) {
  int len = __system_property_get(key, value);
  if (len > 0) return len;
  if (default_value) {
    strlcpy(value, default_value, 92);
    return strlen(value);
  }
  value[0] = 0;
  return 0;
}

static void LoadSystemProps() {
  for (const char* f : {"/mnt/system/system/build.prop", "/mnt/system/build.prop",
                        "/system_root/system/build.prop"}) {
    std::string text;
    if (!android::base::ReadFileToString(f, &text)) continue;
    for (const auto& line : android::base::Split(text, "\n")) {
      for (const char* key : {"ro.build.version.release", "ro.build.version.security_patch"}) {
        std::string k = std::string(key) + "=";
        if (android::base::StartsWith(line, k)) g_props[key] = android::base::Trim(line.substr(k.size()));
      }
    }
    say("step: system version " + g_props["ro.build.version.release"] + ", patch " +
        g_props["ro.build.version.security_patch"] + " (" + f + ")");
    return;
  }
  say("warn: system build.prop not readable; keymaster sees recovery's own version");
}

// ---------------------------------------------------------------------------
// qseecomd and Keymaster
static pid_t g_qsee = -1;

static bool QseeRunning() {
  std::unique_ptr<DIR, int (*)(DIR*)> d(opendir("/proc"), closedir);
  while (dirent* e = d ? readdir(d.get()) : nullptr) {
    std::string comm;
    if (android::base::ReadFileToString(std::string("/proc/") + e->d_name + "/comm", &comm) &&
        android::base::Trim(comm) == "qseecomd")
      return true;
  }
  return false;
}

static bool StartQsee() {
  // The TA needs the listeners (RPMB, secure storage) of a running qseecomd.
  if (QseeRunning()) return true;
  android::base::SetProperty("vendor.sys.listeners.registered", "false");
  // qseecomd drops to uid system before it registers the file system listener
  // that serves the gatekeeper failure records (see qsee_node.h).
  for (const auto& n : qsee_node::kNodes) {
    struct stat st;
    if (stat(n.path, &st) != 0) continue;  // not every kernel has every node
    if (!qsee_node::Prepare(n.path, n.mode, n.owner, n.group))
      say(std::string("warn: ") + n.path + " not " + n.owner_name + ":" + n.group_name);
  }
  // The ramdisk copy is not executable (copied file); run it from tmpfs.
  std::string bin;
  if (!android::base::ReadFileToString("/kmlib/qseecomd", &bin) ||
      !android::base::WriteStringToFile(bin, "/tmp/qseecomd", 0755, 0, 0)) {
    say("error: qseecomd not available");
    return false;
  }
  g_qsee = fork();
  if (g_qsee == 0) {
    setenv("LD_LIBRARY_PATH", "/kmlib", 1);
    execl("/tmp/qseecomd", "qseecomd", nullptr);
    _exit(127);
  }
  for (int i = 0; i < 100; ++i) {
    if (android::base::GetProperty("vendor.sys.listeners.registered", "") == "true" ||
        android::base::GetProperty("sys.listeners.registered", "") == "true") {
      say("step: qseecomd listeners registered");
      return true;
    }
    int st;
    if (waitpid(g_qsee, &st, WNOHANG) == g_qsee) {
      say("error: qseecomd exited, status " + std::to_string(st));
      g_qsee = -1;
      return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  say("warn: qseecomd listeners not reported after 10 s; trying keymaster anyway");
  return true;
}

static void StopQsee() {
  if (g_qsee > 0) {
    kill(g_qsee, SIGTERM);
    waitpid(g_qsee, nullptr, 0);
    g_qsee = -1;
  }
}

// The keymaster TA image (skeymast.mdt) is loaded from the modem firmware partition.
static bool MountFirmware() {
  struct stat st;
  if (stat("/vendor/firmware_mnt/image", &st) == 0) return true;
  mkdir("/vendor/firmware_mnt", 0755);
  if (mount("/dev/block/bootdevice/by-name/apnhlos", "/vendor/firmware_mnt", "vfat",
            MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, "shortname=lower") != 0) {
    say(std::string("error: firmware partition not mounted: ") + strerror(errno));
    return false;
  }
  say("step: firmware partition mounted read-only");
  return true;
}

static sp<IKeymasterDevice> g_km;

static bool KmInit() {
  void* h = dlopen("/kmlib/libskeymaster4device.so", RTLD_NOW | RTLD_GLOBAL);
  if (!h) {
    say(std::string("error: dlopen libskeymaster4device: ") + dlerror());
    return false;
  }
  using Fn = IKeymasterDevice* (*)(SecurityLevel);
  auto fn = reinterpret_cast<Fn>(
      dlsym(h, "_ZN10skeymaster22CreateSKeymasterDeviceEN7android8hardware9keymaster4V4_013SecurityLevelE"));
  if (!fn) {
    say("error: CreateSKeymasterDevice not found");
    return false;
  }
  g_km = fn(SecurityLevel::TRUSTED_ENVIRONMENT);
  if (!g_km) {
    say("error: keymaster device not created");
    return false;
  }
  std::string name;
  g_km->getHardwareInfo([&](SecurityLevel, const android::hardware::hidl_string& n,
                            const android::hardware::hidl_string& a) {
    name = std::string(n) + " / " + std::string(a);
  });
  say("step: keymaster " + name);
  // Keystore does HMAC sharing at boot; the TA authorises operations only after it.
  ErrorCode err = ErrorCode::UNKNOWN_ERROR;
  HmacSharingParameters hp;
  g_km->getHmacSharingParameters([&](ErrorCode e, const HmacSharingParameters& p) { err = e; hp = p; });
  if (err != ErrorCode::OK) {
    say("warn: getHmacSharingParameters: " + toString(err));
    return true;
  }
  hidl_vec<HmacSharingParameters> all{hp};
  g_km->computeSharedHmac(all, [&](ErrorCode e, const hidl_vec<uint8_t>&) { err = e; });
  say("step: keymaster HMAC sharing " + toString(err));
  return true;
}

static KeyParameter P(Tag t) { KeyParameter p; p.tag = t; return p; }
static KeyParameter PBlockGcm() { auto p = P(Tag::BLOCK_MODE); p.f.blockMode = BlockMode::GCM; return p; }
static KeyParameter PPadNone() { auto p = P(Tag::PADDING); p.f.paddingMode = PaddingMode::NONE; return p; }
static KeyParameter PMac128() { auto p = P(Tag::MAC_LENGTH); p.f.integer = 128; return p; }
static KeyParameter PAes() { auto p = P(Tag::ALGORITHM); p.f.algorithm = Algorithm::AES; return p; }
static KeyParameter PBytes(Tag t, const std::string& s) {
  auto p = P(t);
  p.blob = hidl_vec<uint8_t>(s.begin(), s.end());
  return p;
}

// One AES-GCM decrypt with a Keymaster key blob. Never upgrades the blob.
static bool KmDecrypt(std::string blob, std::vector<KeyParameter> params,
                      const std::string& input, std::string* out, const std::string& what,
                      const HardwareAuthToken& auth = HardwareAuthToken()) {
  // Blobs made through keystore2's km_compat carry this prefix before the
  // Keymaster 4 blob itself.
  static const std::string kHwPrefix("pKMblob\0", 8);
  if (blob.compare(0, kHwPrefix.size(), kHwPrefix) == 0) blob = blob.substr(kHwPrefix.size());
  // The purpose goes only as begin()'s argument: the Samsung HAL adds it to
  // the parameters itself, and a second copy fails the operation in the TA.
  ErrorCode err = ErrorCode::UNKNOWN_ERROR;
  uint64_t handle = 0;
  auto r = g_km->begin(KeyPurpose::DECRYPT, hidl_vec<uint8_t>(blob.begin(), blob.end()),
                       hidl_vec<KeyParameter>(params), auth,
                       [&](ErrorCode e, const hidl_vec<KeyParameter>&, uint64_t h) {
                         err = e;
                         handle = h;
                       });
  if (!r.isOk() || err != ErrorCode::OK) {
    say("error: keymaster begin for " + what + ": " + toString(err) +
        (err == ErrorCode::KEY_REQUIRES_UPGRADE ? " (not upgrading: recovery never rewrites keys)" : ""));
    return false;
  }
  out->clear();
  // Data goes through update(), finish() gets the rest (none): the TA
  // rejects GCM decrypt input passed to finish().
  size_t pos = 0;
  while (pos < input.size()) {
    uint32_t used = 0;
    std::string chunk = input.substr(pos);
    r = g_km->update(handle, {}, hidl_vec<uint8_t>(chunk.begin(), chunk.end()), auth,
                     VerificationToken(),
                     [&](ErrorCode e, uint32_t c, const hidl_vec<KeyParameter>&, const hidl_vec<uint8_t>& o) {
                       err = e;
                       used = c;
                       out->append(o.begin(), o.end());
                     });
    if (!r.isOk() || err != ErrorCode::OK || used == 0) {
      say("error: keymaster update for " + what + ": " + toString(err));
      g_km->abort(handle);
      return false;
    }
    pos += used;
  }
  std::string rest = input.substr(pos);
  r = g_km->finish(handle, {}, hidl_vec<uint8_t>(rest.begin(), rest.end()), {}, auth,
                   VerificationToken(),
                   [&](ErrorCode e, const hidl_vec<KeyParameter>&, const hidl_vec<uint8_t>& o) {
                     err = e;
                     out->append(o.begin(), o.end());
                   });
  if (!r.isOk() || err != ErrorCode::OK) {
    say("error: keymaster finish for " + what + ": " + toString(err));
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
using lskf::GcmDecrypt;
using lskf::HashWithPrefix;

static bool ReadFile(const std::string& f, std::string* s) {
  return android::base::ReadFileToString(f, s);
}

// vold retrieveKey(): |secret| empty for device keys.
static bool RetrieveKey(const std::string& dir, const std::string& secret, std::string* key) {
  std::string version, secdis, enc, blob;
  if (!ReadFile(dir + "/version", &version) || version != "1") {
    say("error: " + dir + ": no version 1 key");
    return false;
  }
  std::string appId;
  if (ReadFile(dir + "/secdiscardable", &secdis)) appId = HashWithPrefix("Android secdiscardable SHA512", secdis);
  appId += secret;
  if (!ReadFile(dir + "/encrypted_key", &enc) || enc.size() < 28) {
    say("error: " + dir + "/encrypted_key unreadable");
    return false;
  }
  if (ReadFile(dir + "/keymaster_key_blob", &blob)) {
    std::vector<KeyParameter> params{PBlockGcm(), PPadNone(), PMac128(),
                                     PBytes(Tag::APPLICATION_ID, appId),
                                     PBytes(Tag::NONCE, enc.substr(0, 12))};
    return KmDecrypt(blob, params, enc.substr(12), key, dir);
  }
  std::string k = HashWithPrefix("Android key wrapping key generation SHA512", appId);
  k.resize(32);
  if (!GcmDecrypt(k, enc, key)) {
    say("error: " + dir + ": key does not open with this secret");
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// Layer 1: dm-default-key + mount
static bool SetupMetadata(std::string* dm_path) {
  const std::string blk = "/dev/block/bootdevice/by-name/userdata";
  auto& dm = android::dm::DeviceMapper::Instance();
  if (dm.GetState("userdata") == android::dm::DmDeviceState::ACTIVE) {
    if (dm.GetDmDevicePathByName("userdata", dm_path)) {
      say("step: dm userdata already active: " + *dm_path);
      return true;
    }
  }
  std::string key;
  if (!RetrieveKey("/metadata/vold/metadata_encryption/key", "", &key)) return false;
  if (key.size() != 64) {
    say("error: metadata key has " + std::to_string(key.size()) + " bytes, expected 64");
    return false;
  }
  say("step: metadata key unwrapped");
  int fd = open(blk.c_str(), O_RDONLY | O_CLOEXEC);
  uint64_t bytes = 0;
  if (fd < 0 || ioctl(fd, BLKGETSIZE64, &bytes) != 0) {
    say("error: size of " + blk);
    if (fd >= 0) close(fd);
    return false;
  }
  close(fd);
  uint64_t sectors = (bytes / 512) & ~7ULL;
  static const char* hx = "0123456789abcdef";
  std::string hex;
  for (unsigned char c : key) { hex += hx[c >> 4]; hex += hx[c & 15]; }
  android::dm::DmTable table;
  auto target = std::make_unique<android::dm::DmTargetDefaultKey>(0, sectors, "aes-xts-plain64", hex, blk, 0);
  target->SetSetDun();  // options format v2 always sets the DUN (vold does the same)
  table.AddTarget(std::move(target));
  if (!dm.CreateDevice("userdata", table, dm_path, std::chrono::seconds(5))) {
    say("error: dm-default-key device not created");
    return false;
  }
  say("step: dm-default-key " + *dm_path);
  return true;
}

static bool IsMounted(const char* mp) {
  std::string m;
  ReadFile("/proc/self/mounts", &m);
  for (const auto& l : android::base::Split(m, "\n")) {
    auto f = android::base::Split(l, " ");
    if (f.size() > 1 && f[1] == mp) return true;
  }
  return false;
}

static bool MountData(const std::string& dev, bool* ro) {
  const char* opts = "discard,usrquota,grpquota,fsync_mode=nobarrier,reserve_root=32768,resgid=5678,inlinecrypt";
  mkdir("/data", 0771);
  *ro = false;
  if (mount(dev.c_str(), "/data", "f2fs", MS_NOATIME | MS_NOSUID | MS_NODEV, opts) == 0) return true;
  say(std::string("warn: read-write mount failed: ") + strerror(errno) + "; trying read-only");
  if (mount(dev.c_str(), "/data", "f2fs", MS_NOATIME | MS_NOSUID | MS_NODEV | MS_RDONLY, opts) == 0) {
    *ro = true;
    return true;
  }
  say(std::string("error: mount /data: ") + strerror(errno));
  return false;
}

// ---------------------------------------------------------------------------
// Layer 2/3: fscrypt v2 keys
static bool AddKey(const std::string& raw, const std::string& what) {
  std::vector<uint8_t> buf(sizeof(fscrypt_add_key_arg) + raw.size(), 0);
  auto* arg = reinterpret_cast<fscrypt_add_key_arg*>(buf.data());
  arg->key_spec.type = FSCRYPT_KEY_SPEC_TYPE_IDENTIFIER;
  arg->raw_size = raw.size();
  memcpy(arg->raw, raw.data(), raw.size());
  int fd = open("/data", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  int rc = fd < 0 ? -1 : ioctl(fd, FS_IOC_ADD_ENCRYPTION_KEY, arg);
  int e = errno;
  if (fd >= 0) close(fd);
  memset(buf.data(), 0, buf.size());
  if (rc != 0) {
    say("error: add " + what + " key: " + strerror(e));
    return false;
  }
  say("step: " + what + " key installed");
  return true;
}

// Minimal read-only SQLite table reader (enough for the keystore2 database).
struct Sql {
  std::string db;
  uint32_t ps = 4096, usable = 4096;
  bool Open(const std::string& f) {
    if (!ReadFile(f, &db) || db.size() < 100 || db.compare(0, 15, "SQLite format 3") != 0) return false;
    ps = (uint8_t(db[16]) << 8) | uint8_t(db[17]);
    if (ps == 1) ps = 65536;
    usable = ps - uint8_t(db[20]);
    return true;
  }
  const uint8_t* Page(uint32_t n) {
    if (n == 0 || uint64_t(n) * ps > db.size()) return nullptr;
    return reinterpret_cast<const uint8_t*>(db.data()) + uint64_t(n - 1) * ps;
  }
  static uint64_t Varint(const uint8_t* p, int* len) {
    uint64_t v = 0;
    for (int i = 0; i < 9; ++i) {
      if (i == 8) { v = (v << 8) | p[i]; *len = 9; return v; }
      v = (v << 7) | (p[i] & 0x7f);
      if (!(p[i] & 0x80)) { *len = i + 1; return v; }
    }
    return v;
  }
  struct Val { int type = 0; int64_t i = 0; std::string s; };  // 0 null, 1 int, 2 bytes
  using Row = std::vector<Val>;
  bool Payload(const uint8_t* cell, const uint8_t* end, std::string* out, int64_t* rowid) {
    int n;
    uint64_t size = Varint(cell, &n);
    cell += n;
    *rowid = Varint(cell, &n);
    cell += n;
    uint64_t X = usable - 35, M = ((usable - 12) * 32 / 255) - 23, local;
    if (size <= X) local = size;
    else { uint64_t K = M + ((size - M) % (usable - 4)); local = K <= X ? K : M; }
    if (cell + local > end) return false;
    out->assign(reinterpret_cast<const char*>(cell), local);
    if (local < size) {
      uint32_t ov = (cell[local] << 24) | (cell[local + 1] << 16) | (cell[local + 2] << 8) | cell[local + 3];
      while (out->size() < size && ov) {
        const uint8_t* p = Page(ov);
        if (!p) return false;
        uint32_t next = (p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
        size_t take = std::min<uint64_t>(usable - 4, size - out->size());
        out->append(reinterpret_cast<const char*>(p + 4), take);
        ov = next;
      }
    }
    return out->size() == size;
  }
  static Row Record(const std::string& pl, int64_t rowid) {
    Row row;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(pl.data());
    int n;
    uint64_t hdr = Varint(p, &n);
    size_t h = n, body = hdr;
    while (h < hdr && body <= pl.size()) {
      uint64_t t = Varint(p + h, &n);
      h += n;
      Val v;
      static const int isz[] = {0, 1, 2, 3, 4, 6, 8};
      if (t == 0) { v.type = 0; }
      else if (t <= 6) {
        int64_t x = int8_t(p[body]);
        for (int i = 1; i < isz[t]; ++i) x = (x << 8) | p[body + i];
        v.type = 1; v.i = x; body += isz[t];
      } else if (t == 7) { body += 8; }
      else if (t == 8 || t == 9) { v.type = 1; v.i = t - 8; }
      else if (t >= 12) {
        size_t len = (t - 12) / 2;
        v.type = 2; v.s = pl.substr(body, len); body += len;
      }
      row.push_back(v);
    }
    if (!row.empty() && row[0].type == 0) { row[0].type = 1; row[0].i = rowid; }  // INTEGER PRIMARY KEY
    return row;
  }
  void Walk(uint32_t pg, std::vector<Row>* rows, int depth = 0) {
    const uint8_t* p = Page(pg);
    if (!p || depth > 20) return;
    const uint8_t* h = pg == 1 ? p + 100 : p;
    int type = h[0], cells = (h[3] << 8) | h[4];
    const uint8_t* ptrs = h + (type == 0x05 ? 12 : 8);
    for (int i = 0; i < cells; ++i) {
      const uint8_t* c = p + ((ptrs[2 * i] << 8) | ptrs[2 * i + 1]);
      if (type == 0x05) Walk((c[0] << 24) | (c[1] << 16) | (c[2] << 8) | c[3], rows, depth + 1);
      else if (type == 0x0d) {
        std::string pl;
        int64_t rowid;
        if (Payload(c, p + ps, &pl, &rowid)) rows->push_back(Record(pl, rowid));
      }
    }
    if (type == 0x05) Walk((h[8] << 24) | (h[9] << 16) | (h[10] << 8) | h[11], rows, depth + 1);
  }
  std::vector<Row> Table(const std::string& name) {
    std::vector<Row> master, rows;
    Walk(1, &master);
    for (auto& r : master)
      if (r.size() >= 4 && r[0].s == "table" && r[1].s == name && r[3].type == 1) Walk(r[3].i, &rows);
    return rows;
  }
};

// Gatekeeper (Samsung legacy HAL module): verifies the credential for
// fakeUserId(0) = 100000 and returns the auth token the protector key needs.
// 0 ok, >0 throttled for that many ms, <0 wrong credential or error.
static int GatekeeperVerify(const std::string& handle, const std::string& gk_password, HardwareAuthToken* out) {
  void* h = dlopen("/kmlib/hw/gatekeeper.mdfpp.so", RTLD_NOW);
  if (!h) {
    say(std::string("error: gatekeeper module: ") + dlerror());
    return -1000;
  }
  auto* module = static_cast<hw_module_t*>(dlsym(h, HAL_MODULE_INFO_SYM_AS_STR));
  hw_device_t* dev = nullptr;
  if (!module || !module->methods || module->methods->open(module, HARDWARE_GATEKEEPER, &dev) != 0 || !dev) {
    say("error: gatekeeper device not opened");
    return -1000;
  }
  auto* gk = reinterpret_cast<gatekeeper_device_t*>(dev);
  uint8_t* token = nullptr;
  uint32_t token_len = 0;
  bool reenroll = false;
  int rc = gk->verify(gk, 100000, 0, reinterpret_cast<const uint8_t*>(handle.data()), handle.size(),
                      reinterpret_cast<const uint8_t*>(gk_password.data()), gk_password.size(), &token,
                      &token_len, &reenroll);
  if (rc == 0) {
    lskf::AuthToken at;
    if (!token || !lskf::ParseAuthToken(token, token_len, &at)) {
      say("error: gatekeeper auth token has " + std::to_string(token_len) + " bytes");
      rc = -1000;
    } else {
      out->challenge = at.challenge;
      out->userId = at.user_id;
      out->authenticatorId = at.authenticator_id;
      out->authenticatorType = static_cast<HardwareAuthenticatorType>(at.authenticator_type);
      out->timestamp = at.timestamp_ms;
      out->mac = hidl_vec<uint8_t>(at.hmac.begin(), at.hmac.end());
      say("step: gatekeeper accepted the credential");
    }
  }
  free(token);
  dev->close(dev);
  return rc;
}

// The LSKF protector of user 0: an spblob of type 0 (token protectors are
// type 1); one with password data first.
static std::string Protector(const std::string& spdir) {
  std::string handle;
  bool with_pwd = false;
  if (DIR* d = opendir(spdir.c_str())) {
    while (dirent* e = readdir(d)) {
      std::string n = e->d_name, blob;
      if (!android::base::EndsWith(n, ".spblob")) continue;
      const std::string h = n.substr(0, n.size() - 7);
      lskf::SpBlob sb;
      if (!ReadFile(spdir + n, &blob) || !lskf::ParseSpBlob(blob, &sb)) {
        say("info: protector " + h + " skipped (not LSKF based)");
        continue;
      }
      struct stat st;
      const bool pwd = stat((spdir + h + ".pwd").c_str(), &st) == 0;
      if (handle.empty() || (pwd && !with_pwd)) handle = h, with_pwd = pwd;
    }
    closedir(d);
  }
  return handle;
}

// User 0 CE. |credential| null: unlock only when there is no screen lock.
// 0 unlocked, 3 credential needed or failure, 4 wrong credential, 5 throttled.
static int UnlockUser0Ce(const std::string* credential) {
  const std::string spdir = "/data/system_de/0/spblob/";
  std::string handle = Protector(spdir);
  if (handle.empty()) {
    say("error: no synthetic password blob for user 0");
    return 3;
  }
  struct stat st;
  if (stat((spdir + handle + ".weaver").c_str(), &st) == 0) {
    say("error: this protector uses Weaver, which recovery does not support");
    return 3;
  }
  std::string pwd_bytes;
  lskf::PasswordData pd;
  const bool has_pwd = ReadFile(spdir + handle + ".pwd", &pwd_bytes);
  if (has_pwd && !lskf::ParsePasswordData(pwd_bytes, &pd)) {
    say("error: password data unreadable");
    return 3;
  }
  const bool locked = has_pwd && !pd.password_handle.empty() && pd.credential_type != lskf::kNone;
  if (locked && !credential) {
    say(std::string("locked: ") + lskf::KindName(pd.credential_type));
    return 3;
  }
  std::string spblob, secdis;
  lskf::SpBlob sb;
  if (!ReadFile(spdir + handle + ".spblob", &spblob) || !ReadFile(spdir + handle + ".secdis", &secdis) ||
      !lskf::ParseSpBlob(spblob, &sb)) {
    say("error: spblob/secdis unreadable or of an unknown format");
    return 3;
  }
  std::string stretched;
  if (!lskf::StretchLskf(credential ? *credential : "", locked ? &pd : nullptr, &stretched)) {
    say("error: scrypt failed");
    return 3;
  }
  HardwareAuthToken auth;
  if (locked) {
    int rc = GatekeeperVerify(pd.password_handle, lskf::GkPassword(stretched), &auth);
    if (rc > 0) {
      say("retry: " + std::to_string(rc));
      return 5;
    }
    if (rc < 0) {
      say(rc == -1000 ? "error: gatekeeper unavailable" : "wrong: credential rejected");
      return rc == -1000 ? 3 : 4;
    }
  }
  // Protector key from keystore2: Domain SELINUX (2), namespace 103 (locksettings).
  Sql sql;
  if (!sql.Open("/data/misc/keystore/persistent.sqlite")) {
    say("error: keystore2 database unreadable");
    return 3;
  }
  const std::string alias = lskf::ProtectorKeyAlias(handle);
  int64_t keyid = 0;
  bool found = false;
  for (auto& r : sql.Table("keyentry")) {
    if (r.size() >= 5 && r[4].type == 2 && r[4].s == alias && r[2].i == 2 && r[3].i == 103) {
      keyid = r[0].i;
      found = true;
    }
  }
  if (!found) {
    say("error: protector key " + alias + " not in keystore2");
    return 3;
  }
  std::string kmblob;
  int64_t best = INT64_MIN;
  for (auto& r : sql.Table("blobentry")) {
    // id, subcomponent_type (0 = key blob), keyentryid, blob
    if (r.size() >= 4 && r[1].i == 0 && r[2].i == keyid && r[3].type == 2 && r[0].i >= best) {
      best = r[0].i;
      kmblob = r[3].s;
    }
  }
  if (kmblob.empty()) {
    say("error: no key blob for " + alias);
    return 3;
  }
  say("step: protector key found (" + std::to_string(kmblob.size()) + " bytes)");
  std::vector<KeyParameter> params{PAes(), PBlockGcm(), PPadNone(),
                                   PBytes(Tag::NONCE, sb.keystore_part.substr(0, 12)), PMac128()};
  std::string inter, sp;
  if (!KmDecrypt(kmblob, params, sb.keystore_part.substr(12), &inter, "synthetic password protector", auth))
    return 3;
  if (!lskf::UnwrapSp(inter, lskf::ProtectorSecretFromSecdiscardable(stretched, secdis), &sp)) {
    say("error: synthetic password does not open");
    return 3;
  }
  std::string ce;
  if (!RetrieveKey("/data/misc/vold/user_keys/ce/0/current", lskf::FbeSecret(sb.version, sp), &ce)) return 3;
  return AddKey(ce, "user 0 CE") ? 0 : 3;
}

int main(int argc, char** argv) {
  // Recovery has no logd: the vendor keymaster's own log lines go to stderr.
  __android_log_set_logger(__android_log_stderr_logger);
  __android_log_set_minimum_priority(ANDROID_LOG_DEBUG);
  say("step: data decryption start");
  LoadSystemProps();
  // --probe: /data already unlocked elsewhere; unwrap every key again and
  // install them (idempotent), without device-mapper or mount changes.
  if (argc > 1 && std::string(argv[1]) == "--probe") {
    std::string key;
    if (!MountFirmware() || !StartQsee() || !KmInit()) return 1;
    bool ok = RetrieveKey("/metadata/vold/metadata_encryption/key", "", &key) && key.size() == 64;
    say(std::string("probe: metadata key ") + (ok ? "ok" : "FAILED"));
    ok = RetrieveKey("/data/unencrypted/key", "", &key) && AddKey(key, "system DE");
    ok = ok && RetrieveKey("/data/misc/vold/user_keys/de/0", "", &key) && AddKey(key, "user 0 DE");
    int ce = UnlockUser0Ce(nullptr);
    g_km.clear();
    StopQsee();
    say("probe: DE " + std::string(ok ? "ok" : "FAILED") + ", CE " + (ce == 0 ? "ok" : "FAILED"));
    return ok && ce == 0 ? 0 : 3;
  }
  // --unlock: /data is mounted with the device keys; the screen lock
  // credential comes on stdin (one line; a pattern as digits 1-9).
  if (argc > 1 && std::string(argv[1]) == "--unlock") {
    std::string cred;
    char buf[256];
    if (fgets(buf, sizeof(buf), stdin)) cred = buf;
    memset(buf, 0, sizeof(buf));
    while (!cred.empty() && (cred.back() == '\n' || cred.back() == '\r')) cred.pop_back();
    if (!IsMounted("/data") || cred.empty()) {
      say("error: /data not mounted or no credential");
      return 3;
    }
    if (!MountFirmware() || !StartQsee() || !KmInit()) {
      StopQsee();
      return 3;
    }
    int rc = UnlockUser0Ce(&cred);
    std::fill(cred.begin(), cred.end(), '\0');
    g_km.clear();
    StopQsee();
    if (rc == 0) say("done: /data decrypted");
    return rc;
  }
  if (IsMounted("/data")) {
    say("step: /data already mounted");
    return 0;
  }
  if (!IsMounted("/metadata")) {
    say("error: /metadata not mounted");
    return 1;
  }
  if (!MountFirmware() || !StartQsee() || !KmInit()) {
    StopQsee();
    return 1;
  }
  std::string dev;
  bool ro = false;
  if (!SetupMetadata(&dev) || !MountData(dev, &ro)) {
    StopQsee();
    return 1;
  }
  say(std::string("step: /data mounted ") + (ro ? "read-only" : "read-write"));
  int rc = 0;
  std::string key;
  if (!RetrieveKey("/data/unencrypted/key", "", &key) || !AddKey(key, "system DE")) rc = 3;
  if (rc == 0 && (!RetrieveKey("/data/misc/vold/user_keys/de/0", "", &key) || !AddKey(key, "user 0 DE"))) rc = 3;
  if (rc == 0) rc = UnlockUser0Ce(nullptr);
  std::fill(key.begin(), key.end(), '\0');
  g_km.clear();
  StopQsee();
  say(rc == 0 ? "done: /data decrypted" : "done: /data mounted, user 0 still encrypted");
  return rc;
}
