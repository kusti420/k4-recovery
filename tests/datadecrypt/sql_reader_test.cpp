// sql_reader: reads the keystore2-shaped tables of a real SQLite file (made by
// python's sqlite3, with blobs that spill to overflow pages), and survives
// thousands of damaged copies of it without reading outside the file (run
// under AddressSanitizer by run.sh).
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include <fstream>
#include <random>
#include <sstream>

#include "../../datadecrypt/sql_reader.h"

static std::string Slurp(const char* f) {
  std::ifstream in(f, std::ios::binary);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

int main(int argc, char** argv) {
  assert(argc == 2);
  const std::string db = Slurp(argv[1]);
  sql_reader::Reader r;
  assert(r.Load(db));
  // gen: keyentry(id INTEGER PRIMARY KEY, key_type, domain, namespace, alias)
  // rows i = 1..300: domain 2, namespace 103 for i % 7 == 0, alias "k<i>".
  auto keys = r.Table("keyentry");
  assert(keys.size() == 300);
  size_t locksettings = 0;
  for (auto& k : keys) {
    assert(k.size() >= 5 && k[4].type == 2 && k[4].s == "k" + std::to_string(k[0].i));
    if (k[2].i == 2 && k[3].i == 103) ++locksettings;
    if (k[0].i == 5) assert(k[1].i == -5);  // negative ints keep their sign
  }
  assert(locksettings == 300 / 7);
  // blobentry(id INTEGER PRIMARY KEY, subcomponent_type, keyentryid, blob): blob i is
  // i*97 bytes of (i + j) & 255, up to ~29 KB, beyond one page.
  auto blobs = r.Table("blobentry");
  assert(blobs.size() == 300);
  for (auto& b : blobs) {
    const int64_t i = b[0].i;
    assert(b[2].i == i && b[3].type == 2 && b[3].s.size() == static_cast<size_t>(i * 97));
    for (size_t j = 0; j < b[3].s.size(); ++j) assert(uint8_t(b[3].s[j]) == ((i + j) & 255));
  }
  // Damaged copies: random bytes changed after the header, and cut files.
  std::mt19937 rng(1);
  for (int round = 0; round < 3000; ++round) {
    std::string bad = db;
    if (round % 10 == 9) {
      bad.resize(100 + rng() % (db.size() - 100));
    } else {
      for (int k = 0; k < 1 + round % 8; ++k) bad[100 + rng() % (bad.size() - 100)] = char(rng());
    }
    sql_reader::Reader d;
    if (!d.Load(bad)) continue;
    d.Table("keyentry");
    d.Table("blobentry");
  }
  // Header values that would underflow the usable size.
  std::string tiny = db;
  tiny[16] = 0, tiny[17] = 0x40;  // page size 64
  assert(!sql_reader::Reader().Load(tiny));
  std::string reserved = db;
  reserved[20] = char(255);
  sql_reader::Reader rr;
  if (rr.Load(reserved)) rr.Table("keyentry");
  printf("sql_reader: ok\n");
  return 0;
}
