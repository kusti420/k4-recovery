// Host test of datadecrypt/lskf.h against vectors from gen_vectors.py
// (Python's hashlib and cryptography, written from AOSP's Java code).
#include <cassert>
#include <cstdio>

#include "../../datadecrypt/lskf.h"
#include "vectors.h"

int main() {
  using namespace lskf;
  PasswordData pd;
  assert(ParsePasswordData(kPwd, &pd));
  assert(pd.credential_type == kPin && pd.scrypt_log_n == 11 && pd.scrypt_log_r == 3 && pd.scrypt_log_p == 1);
  assert(pd.salt == kSalt && pd.password_handle == kHandle && pd.pin_length == 4);
  assert(std::string(KindName(pd.credential_type)) == "pin");
  // Truncated or lying lengths are refused, not read past the end.
  for (size_t n = 0; n < kPwd.size() - 4; ++n) {
    PasswordData t;
    if (n < 4 + 3 + 4 + kSalt.size() + 4 + kHandle.size()) assert(!ParsePasswordData(kPwd.substr(0, n), &t));
  }
  std::string bad = kPwd;
  bad[7] = 0x7f;  // salt length huge
  assert(!ParsePasswordData(bad, &pd));
  assert(ParsePasswordData(kPwd, &pd));

  std::string st;
  assert(StretchLskf(kPinText, &pd, &st) && st == kStretched);
  assert(GkPassword(st) == kGkPassword);
  std::string sp;
  assert(UnwrapSp(kIntermediate, ProtectorSecretFromSecdiscardable(st, kSecdis), &sp) && sp == kSp);
  // A wrong PIN does not open it.
  std::string wrong;
  assert(StretchLskf("1235", &pd, &wrong) && wrong != st);
  assert(!UnwrapSp(kIntermediate, ProtectorSecretFromSecdiscardable(wrong, kSecdis), &sp));
  // No credential: the "default-password" token.
  assert(StretchLskf("", nullptr, &st) && st.size() == 32);
  assert(UnwrapSp(kIntermediateNone, ProtectorSecretFromSecdiscardable(st, kSecdis), &sp) && sp == kSp);
  assert(FbeSecret(3, kSp) == kFbe3 && FbeSecret(2, kSp) == kFbe2 && FbeSecret(1, kSp) == kFbe2);

  // Protector key alias is %x: leading zeros of the 016x file name go.
  assert(ProtectorKeyAlias("0a1b2c3d4e5f6071") == "synthetic_password_a1b2c3d4e5f6071");
  assert(ProtectorKeyAlias("f0e1d2c3b4a59687") == "synthetic_password_f0e1d2c3b4a59687");
  assert(ProtectorKeyAlias("0000000000000001") == "synthetic_password_1");

  SpBlob sb;
  std::string blob = std::string("\x03\x00", 2) + kIntermediate;
  assert(ParseSpBlob(blob, &sb) && sb.version == 3 && sb.keystore_part == kIntermediate);
  blob[1] = 1;  // token based protector: not ours
  assert(!ParseSpBlob(blob, &sb));
  assert(!ParseSpBlob(std::string("\x03\x00", 2), &sb));

  AuthToken at;
  assert(ParseAuthToken(reinterpret_cast<const uint8_t*>(kToken.data()), kToken.size(), &at));
  assert(at.challenge == 0 && at.user_id == 0x1122334455667788ULL && at.authenticator_id == 0x99aabbccddeeff00ULL);
  assert(at.authenticator_type == 1 && at.timestamp_ms == 123456 && at.hmac == kMac);
  assert(!ParseAuthToken(reinterpret_cast<const uint8_t*>(kToken.data()), 68, &at));

  assert(ValidPattern("1235") && ValidPattern("123456789") && !ValidPattern("123") && !ValidPattern("1123") &&
         !ValidPattern("1230"));
  puts("PASS lskf: PasswordData, scrypt, gatekeeper password, SP unwrap, FBE secret, alias, auth token");
}
