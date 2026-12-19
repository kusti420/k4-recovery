#pragma once
// Minimal read-only SQLite table reader (enough for the keystore2 database).
// Every read is bounds checked: a damaged database gives fewer rows, never a
// read outside the file (host test: tests/datadecrypt/sql_reader_test.cpp).
#include <stdint.h>

#include <algorithm>
#include <string>
#include <vector>

namespace sql_reader {

struct Reader {
  std::string db;
  uint32_t ps = 4096, usable = 4096;

  // |bytes|: the whole database file.
  bool Load(std::string bytes) {
    db = std::move(bytes);
    if (db.size() < 100 || db.compare(0, 15, "SQLite format 3") != 0) return false;
    ps = (uint8_t(db[16]) << 8) | uint8_t(db[17]);
    if (ps == 1) ps = 65536;
    // A power of two from 512 to 65536; the reserved bytes leave at least 480 usable.
    if (ps < 512 || (ps & (ps - 1)) != 0) return false;
    const uint32_t reserved = uint8_t(db[20]);
    if (ps - reserved < 480) return false;
    usable = ps - reserved;
    return true;
  }

  const uint8_t* Page(uint32_t n) const {
    if (n == 0 || uint64_t(n) * ps > db.size()) return nullptr;
    return reinterpret_cast<const uint8_t*>(db.data()) + uint64_t(n - 1) * ps;
  }

  // A varint at |p| that must end before |end|. False when it runs past it.
  static bool Varint(const uint8_t* p, const uint8_t* end, uint64_t* v, int* len) {
    *v = 0;
    for (int i = 0; i < 9; ++i) {
      if (p + i >= end) return false;
      if (i == 8) {
        *v = (*v << 8) | p[i];
        *len = 9;
        return true;
      }
      *v = (*v << 7) | (p[i] & 0x7f);
      if (!(p[i] & 0x80)) {
        *len = i + 1;
        return true;
      }
    }
    return false;
  }

  struct Val {
    int type = 0;  // 0 null, 1 int, 2 bytes
    int64_t i = 0;
    std::string s;
  };
  using Row = std::vector<Val>;

  bool Payload(const uint8_t* cell, const uint8_t* end, std::string* out, int64_t* rowid) const {
    int n;
    uint64_t size, id;
    if (!Varint(cell, end, &size, &n)) return false;
    cell += n;
    if (!Varint(cell, end, &id, &n)) return false;
    cell += n;
    *rowid = static_cast<int64_t>(id);
    const uint64_t X = usable - 35, M = ((usable - 12) * 32 / 255) - 23;
    uint64_t local;
    if (size <= X) {
      local = size;
    } else {
      const uint64_t K = M + ((size - M) % (usable - 4));
      local = K <= X ? K : M;
    }
    if (local > uint64_t(end - cell)) return false;
    out->assign(reinterpret_cast<const char*>(cell), local);
    if (local < size) {
      if (4 > end - (cell + local)) return false;
      const uint8_t* q = cell + local;
      uint32_t ov = (uint32_t(q[0]) << 24) | (q[1] << 16) | (q[2] << 8) | q[3];
      // A chain longer than the file has pages is a loop.
      for (uint64_t hops = 0; out->size() < size && ov && hops <= db.size() / ps; ++hops) {
        const uint8_t* p = Page(ov);
        if (!p) return false;
        const uint32_t next = (uint32_t(p[0]) << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
        const size_t take = std::min<uint64_t>(usable - 4, size - out->size());
        out->append(reinterpret_cast<const char*>(p + 4), take);
        ov = next;
      }
    }
    return out->size() == size;
  }

  static Row Record(const std::string& pl, int64_t rowid) {
    Row row;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(pl.data());
    const uint8_t* end = p + pl.size();
    int n;
    uint64_t hdr;
    if (!Varint(p, end, &hdr, &n) || hdr > pl.size()) return row;
    size_t h = n, body = hdr;
    while (h < hdr) {
      uint64_t t;
      if (!Varint(p + h, p + hdr, &t, &n)) break;
      h += n;
      Val v;
      static const int isz[] = {0, 1, 2, 3, 4, 6, 8};
      if (t == 0) {
        v.type = 0;
      } else if (t <= 6) {
        if (body + isz[t] > pl.size()) break;
        // Big-endian two's complement: sign from the first byte, then raw bytes.
        uint64_t x = static_cast<uint64_t>(static_cast<int64_t>(int8_t(p[body])));
        for (int i = 1; i < isz[t]; ++i) x = (x << 8) | p[body + i];
        v.type = 1;
        v.i = static_cast<int64_t>(x);
        body += isz[t];
      } else if (t == 7) {
        if (body + 8 > pl.size()) break;
        body += 8;
      } else if (t == 8 || t == 9) {
        v.type = 1;
        v.i = t - 8;
      } else if (t >= 12) {
        const uint64_t len = (t - 12) / 2;
        if (len > pl.size() - body) break;
        v.type = 2;
        v.s = pl.substr(body, len);
        body += len;
      }
      row.push_back(v);
    }
    if (!row.empty() && row[0].type == 0) {  // INTEGER PRIMARY KEY
      row[0].type = 1;
      row[0].i = rowid;
    }
    return row;
  }

  void Walk(uint32_t pg, std::vector<Row>* rows, int depth = 0) const {
    const uint8_t* p = Page(pg);
    if (!p || depth > 20) return;
    const uint8_t* end = p + ps;
    const uint8_t* h = pg == 1 ? p + 100 : p;
    const int type = h[0];
    if (type != 0x05 && type != 0x0d) return;
    const int cells = (h[3] << 8) | h[4];
    const uint8_t* ptrs = h + (type == 0x05 ? 12 : 8);
    if (ptrs + 2 * cells > end) return;
    for (int i = 0; i < cells; ++i) {
      const uint32_t off = (ptrs[2 * i] << 8) | ptrs[2 * i + 1];
      if (off >= ps) continue;
      const uint8_t* c = p + off;
      if (type == 0x05) {
        if (end - c < 4) continue;
        Walk((uint32_t(c[0]) << 24) | (c[1] << 16) | (c[2] << 8) | c[3], rows, depth + 1);
      } else {
        std::string pl;
        int64_t rowid;
        if (Payload(c, end, &pl, &rowid)) rows->push_back(Record(pl, rowid));
      }
    }
    if (type == 0x05) Walk((uint32_t(h[8]) << 24) | (h[9] << 16) | (h[10] << 8) | h[11], rows, depth + 1);
  }

  std::vector<Row> Table(const std::string& name) const {
    std::vector<Row> master, rows;
    Walk(1, &master);
    for (auto& r : master)
      if (r.size() >= 4 && r[0].s == "table" && r[1].s == name && r[3].type == 1 && r[3].i > 0 &&
          r[3].i <= UINT32_MAX)
        Walk(static_cast<uint32_t>(r[3].i), &rows);
    return rows;
  }
};

}  // namespace sql_reader
