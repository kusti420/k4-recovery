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
#include <libdm/dm.h>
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
  chmod("/dev/qseecom", 0660);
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
                      const std::string& input, std::string* out, const std::string& what) {
  // Blobs made through keystore2's km_compat carry this prefix before the
  // Keymaster 4 blob itself.
  static const std::string kHwPrefix("pKMblob\0", 8);
  if (blob.compare(0, kHwPrefix.size(), kHwPrefix) == 0) blob = blob.substr(kHwPrefix.size());
  // The purpose goes only as begin()'s argument: the Samsung HAL adds it to
  // the parameters itself, and a second copy fails the operation in the TA.
  ErrorCode err = ErrorCode::UNKNOWN_ERROR;
  uint64_t handle = 0;
  auto r = g_km->begin(KeyPurpose::DECRYPT, hidl_vec<uint8_t>(blob.begin(), blob.end()),
                       hidl_vec<KeyParameter>(params), HardwareAuthToken(),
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
    r = g_km->update(handle, {}, hidl_vec<uint8_t>(chunk.begin(), chunk.end()), HardwareAuthToken(),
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
  r = g_km->finish(handle, {}, hidl_vec<uint8_t>(rest.begin(), rest.end()), {}, HardwareAuthToken(),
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
// Hashes, as in vold KeyStorage.cpp and LockSettings SyntheticPasswordCrypto.
static std::string HashWithPrefix(const char* prefix, const std::string& data) {
  std::string pad = prefix;
  pad.resize(SHA512_CBLOCK);
  SHA512_CTX c;
  SHA512_Init(&c);
  SHA512_Update(&c, pad.data(), pad.size());
  SHA512_Update(&c, data.data(), data.size());
  std::string res(SHA512_DIGEST_LENGTH, '\0');
  SHA512_Final(reinterpret_cast<uint8_t*>(&res[0]), &c);
  return res;
}

static bool GcmDecrypt(const std::string& key32, const std::string& msg, std::string* out) {
  // msg = nonce(12) + ciphertext + tag(16)
  if (msg.size() < 28) return false;
  EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
  bool ok = EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr,
                               reinterpret_cast<const uint8_t*>(key32.data()),
                               reinterpret_cast<const uint8_t*>(msg.data())) == 1;
  out->assign(msg.size() - 28, '\0');
  int len = 0;
  ok = ok && EVP_DecryptUpdate(ctx, reinterpret_cast<uint8_t*>(&(*out)[0]), &len,
                               reinterpret_cast<const uint8_t*>(msg.data() + 12), out->size()) == 1;
  ok = ok && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, 16,
                                 const_cast<char*>(msg.data() + msg.size() - 16)) == 1;
  ok = ok && EVP_DecryptFinal_ex(ctx, reinterpret_cast<uint8_t*>(&(*out)[0]) + len, &len) == 1;
  EVP_CIPHER_CTX_free(ctx);
  return ok;
}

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

static std::string Sp800(const std::string& key, const char* label, const char* context) {
  HMAC_CTX* ctx = HMAC_CTX_new();
  HMAC_Init_ex(ctx, key.data(), key.size(), EVP_sha256(), nullptr);
  auto be32 = [&](uint32_t v) {
    uint8_t b[4] = {uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)};
    HMAC_Update(ctx, b, 4);
  };
  be32(1);
  HMAC_Update(ctx, reinterpret_cast<const uint8_t*>(label), strlen(label));
  uint8_t zero = 0;
  HMAC_Update(ctx, &zero, 1);
  HMAC_Update(ctx, reinterpret_cast<const uint8_t*>(context), strlen(context));
  be32(strlen(context) * 8);
  be32(256);
  std::string out(32, '\0');
  unsigned int len = 0;
  HMAC_Final(ctx, reinterpret_cast<uint8_t*>(&out[0]), &len);
  HMAC_CTX_free(ctx);
  return out;
}

// Returns 0 unlocked, 3 credential needed or failure.
static int UnlockUser0Ce() {
  const std::string spdir = "/data/system_de/0/spblob/";
  std::string handle;
  bool has_pwd = false;
  if (DIR* d = opendir(spdir.c_str())) {
    while (dirent* e = readdir(d)) {
      std::string n = e->d_name;
      if (android::base::EndsWith(n, ".spblob")) handle = n.substr(0, n.size() - 7);
    }
    closedir(d);
  }
  if (handle.empty()) {
    say("error: no synthetic password blob for user 0");
    return 3;
  }
  struct stat st;
  has_pwd = stat((spdir + handle + ".pwd").c_str(), &st) == 0;
  if (has_pwd || stat((spdir + handle + ".weaver").c_str(), &st) == 0) {
    say("locked: user 0 has a screen lock credential; storage stays encrypted (needs PIN)");
    return 3;
  }
  std::string spblob, secdis;
  if (!ReadFile(spdir + handle + ".spblob", &spblob) || spblob.size() < 2 + 12 + 16 ||
      !ReadFile(spdir + handle + ".secdis", &secdis)) {
    say("error: spblob/secdis unreadable");
    return 3;
  }
  int version = uint8_t(spblob[0]);
  if (uint8_t(spblob[1]) != 0 || version < 1 || version > 3) {
    say("error: spblob version " + std::to_string(version) + " type " + std::to_string(uint8_t(spblob[1])));
    return 3;
  }
  // Protector key from keystore2: Domain SELINUX (2), namespace 103 (locksettings).
  Sql sql;
  if (!sql.Open("/data/misc/keystore/persistent.sqlite")) {
    say("error: keystore2 database unreadable");
    return 3;
  }
  int64_t keyid = 0;
  bool found = false;
  for (auto& r : sql.Table("keyentry")) {
    if (r.size() < 5 || r[4].type != 2) continue;
    if (r[4].s == "synthetic_password_" + handle && r[2].i == 2 && r[3].i == 103) {
      keyid = r[0].i;
      found = true;
    }
  }
  if (!found) {
    for (auto& r : sql.Table("keyentry"))
      if (r.size() >= 5 && r[4].s.find("synthetic") != std::string::npos)
        say("info: keyentry id " + std::to_string(r[0].i) + " domain " + std::to_string(r[2].i) +
            " ns " + std::to_string(r[3].i) + " alias " + r[4].s);
    say("error: protector key synthetic_password_" + handle + " not in keystore2");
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
    say("error: no key blob for keyentry " + std::to_string(keyid));
    return 3;
  }
  say("step: protector key found (" + std::to_string(kmblob.size()) + " bytes)");

  std::string iv = spblob.substr(2, 12), ct = spblob.substr(14);
  std::vector<KeyParameter> params{PAes(), PBlockGcm(), PPadNone(), PBytes(Tag::NONCE, iv), PMac128()};
  std::string inter;
  if (!KmDecrypt(kmblob, params, ct, &inter, "synthetic password protector")) return 3;

  std::string token("default-password");
  token.resize(32, '\0');
  std::string appId = token + HashWithPrefix("secdiscardable-transform", secdis);
  std::string k = HashWithPrefix("application-id", appId);
  k.resize(32);
  std::string sp;
  if (!GcmDecrypt(k, inter, &sp)) {
    say("error: synthetic password does not open");
    return 3;
  }
  std::string secret = version == 3 ? Sp800(sp, "fbe-key", "android-synthetic-password-personalization-context")
                                    : HashWithPrefix("fbe-key", sp);
  std::string ce;
  if (!RetrieveKey("/data/misc/vold/user_keys/ce/0/current", secret, &ce)) return 3;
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
    int ce = UnlockUser0Ce();
    g_km.clear();
    StopQsee();
    say("probe: DE " + std::string(ok ? "ok" : "FAILED") + ", CE " + (ce == 0 ? "ok" : "FAILED"));
    return ok && ce == 0 ? 0 : 3;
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
  if (rc == 0) rc = UnlockUser0Ce();
  std::fill(key.begin(), key.end(), '\0');
  g_km.clear();
  StopQsee();
  say(rc == 0 ? "done: /data decrypted" : "done: /data mounted, user 0 still encrypted");
  return rc;
}
