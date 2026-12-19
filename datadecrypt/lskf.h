// Pure crypto and file parsing for /data unlock: vold key storage and the
// LockSettings synthetic password (frameworks/base SyntheticPasswordManager).
// No Android dependencies, so tests/datadecrypt/lskf_test.cpp runs it on the PC.
#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <string>

#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/sha.h>

namespace lskf {

// SHA-512 over the prefix padded to one block (128 bytes), then the data.
// Same as vold hashWithPrefix() and SyntheticPasswordCrypto.personalizedHash().
inline std::string HashWithPrefix(const char* prefix, const std::string& data) {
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

// AES-256-GCM; msg = nonce(12) + ciphertext + tag(16).
inline bool GcmDecrypt(const std::string& key32, const std::string& msg, std::string* out) {
  if (msg.size() < 28 || key32.size() != 32) return false;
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

// NIST SP 800-108 counter mode with HMAC-SHA256, one block (SP800Derive.withContext).
inline std::string Sp800(const std::string& key, const char* label, const char* context) {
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

// LockPatternUtils credential types.
enum CredentialType : int { kNone = -1, kPattern = 1, kPasswordOrPin = 2, kPin = 3, kPassword = 4 };

inline const char* KindName(int type) {
  switch (type) {
    case kPattern: return "pattern";
    case kPin: return "pin";
    case kPassword:
    case kPasswordOrPin: return "password";
    default: return "none";
  }
}

// <protector>.pwd, PasswordData.fromBytes(): big endian.
struct PasswordData {
  int credential_type = kNone;
  int scrypt_log_n = 0, scrypt_log_r = 0, scrypt_log_p = 0;
  std::string salt, password_handle;
  int pin_length = -1;
};

inline bool ParsePasswordData(const std::string& b, PasswordData* pd) {
  size_t pos = 0;
  auto be32 = [&](uint32_t* v) {
    if (pos + 4 > b.size()) return false;
    *v = (uint8_t(b[pos]) << 24) | (uint8_t(b[pos + 1]) << 16) | (uint8_t(b[pos + 2]) << 8) | uint8_t(b[pos + 3]);
    pos += 4;
    return true;
  };
  uint32_t v;
  if (!be32(&v)) return false;
  pd->credential_type = static_cast<int16_t>(v & 0xffff);  // first two bytes ignored (Android 14 note)
  if (pos + 3 > b.size()) return false;
  pd->scrypt_log_n = uint8_t(b[pos++]);
  pd->scrypt_log_r = uint8_t(b[pos++]);
  pd->scrypt_log_p = uint8_t(b[pos++]);
  if (!be32(&v) || v > b.size() - pos) return false;
  pd->salt = b.substr(pos, v);
  pos += v;
  if (!be32(&v)) return false;
  if (static_cast<int32_t>(v) > 0) {
    if (v > b.size() - pos) return false;
    pd->password_handle = b.substr(pos, v);
    pos += v;
  }
  if (be32(&v)) pd->pin_length = static_cast<int32_t>(v);
  return pd->scrypt_log_n < 31 && pd->scrypt_log_r < 31 && pd->scrypt_log_p < 31;
}

constexpr size_t kStretchedLskfLength = 32;

// stretchLskf(): no PasswordData = no credential ("default-password", zero padded).
inline bool StretchLskf(const std::string& credential, const PasswordData* pd, std::string* out) {
  if (!pd) {
    *out = "default-password";
    out->resize(kStretchedLskfLength, '\0');
    return true;
  }
  out->assign(kStretchedLskfLength, '\0');
  uint64_t n = 1ULL << pd->scrypt_log_n, r = 1ULL << pd->scrypt_log_r, p = 1ULL << pd->scrypt_log_p;
  return EVP_PBE_scrypt(credential.data(), credential.size(),
                        reinterpret_cast<const uint8_t*>(pd->salt.data()), pd->salt.size(), n, r, p,
                        256 * 1024 * 1024, reinterpret_cast<uint8_t*>(&(*out)[0]), out->size()) == 1;
}

// A pattern as LockPatternUtils.patternToByteArray(): cell (row*3+col) as '1'..'9'.
inline bool ValidPattern(const std::string& s) {
  if (s.size() < 4 || s.size() > 9) return false;
  bool seen[9] = {};
  for (char c : s) {
    if (c < '1' || c > '9' || seen[c - '1']) return false;
    seen[c - '1'] = true;
  }
  return true;
}

inline std::string GkPassword(const std::string& stretched) {
  return HashWithPrefix("user-gk-authentication", stretched);
}

inline std::string ProtectorSecretFromSecdiscardable(const std::string& stretched, const std::string& secdis) {
  return stretched + HashWithPrefix("secdiscardable-transform", secdis);
}

// getProtectorKeyAlias(): "%x", so without the leading zeros of the file name.
inline std::string ProtectorKeyAlias(const std::string& protector_hex) {
  unsigned long long id = strtoull(protector_hex.c_str(), nullptr, 16);
  char buf[40];
  snprintf(buf, sizeof(buf), "synthetic_password_%llx", id);
  return buf;
}

// spblob: version(1) type(1) then Keystore AES-GCM (iv 12 + ciphertext + tag).
struct SpBlob {
  int version = 0, type = 0;
  std::string keystore_part;  // what Keymaster decrypts: nonce + ciphertext+tag
};

inline bool ParseSpBlob(const std::string& b, SpBlob* sb) {
  if (b.size() < 2 + 12 + 16) return false;
  sb->version = uint8_t(b[0]);
  sb->type = uint8_t(b[1]);
  sb->keystore_part = b.substr(2);
  return sb->version >= 1 && sb->version <= 3 && sb->type == 0;  // 0 = LSKF based
}

// Second layer after Keystore: AES-GCM keyed by personalizedHash("application-id", secret).
inline bool UnwrapSp(const std::string& intermediate, const std::string& protector_secret, std::string* sp) {
  std::string k = HashWithPrefix("application-id", protector_secret);
  k.resize(32);
  return GcmDecrypt(k, intermediate, sp);
}

// The secret vold gets for CE storage (deriveFileBasedEncryptionKey).
inline std::string FbeSecret(int sp_version, const std::string& sp) {
  return sp_version == 3 ? Sp800(sp, "fbe-key", "android-synthetic-password-personalization-context")
                         : HashWithPrefix("fbe-key", sp);
}

// hw_auth_token_t from Gatekeeper: packed, 69 bytes, type and timestamp big endian.
struct AuthToken {
  uint64_t challenge = 0, user_id = 0, authenticator_id = 0, timestamp_ms = 0;
  uint32_t authenticator_type = 0;
  std::string hmac;
};

inline bool ParseAuthToken(const uint8_t* t, size_t len, AuthToken* at) {
  if (len != 69 || t[0] != 0) return false;
  auto le64 = [&](size_t o) { uint64_t v = 0; for (int i = 7; i >= 0; --i) v = (v << 8) | t[o + i]; return v; };
  auto be64 = [&](size_t o) { uint64_t v = 0; for (int i = 0; i < 8; ++i) v = (v << 8) | t[o + i]; return v; };
  at->challenge = le64(1);
  at->user_id = le64(9);
  at->authenticator_id = le64(17);
  at->authenticator_type = (t[25] << 24) | (t[26] << 16) | (t[27] << 8) | t[28];
  at->timestamp_ms = be64(29);
  at->hmac.assign(reinterpret_cast<const char*>(t + 37), 32);
  return true;
}

}  // namespace lskf
