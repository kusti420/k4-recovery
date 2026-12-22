# A keystore2-shaped SQLite file for sql_reader_test.cpp.
import sqlite3, sys
con = sqlite3.connect(sys.argv[1])
con.execute("PRAGMA page_size=4096")
con.execute("CREATE TABLE keyentry (id INTEGER PRIMARY KEY, key_type INTEGER, domain INTEGER, namespace INTEGER, alias BLOB)")
con.execute("CREATE TABLE blobentry (id INTEGER PRIMARY KEY, subcomponent_type INTEGER, keyentryid INTEGER, blob BLOB)")
for i in range(1, 301):
    dom, ns = (2, 103) if i % 7 == 0 else (0, 10000 + i)
    con.execute("INSERT INTO keyentry VALUES (?,?,?,?,?)", (i, -i, dom, ns, ("k%d" % i).encode()))
    con.execute("INSERT INTO blobentry VALUES (?,?,?,?)", (i, 0, i, bytes(((i + j) & 255) for j in range(i * 97))))
con.commit()
con.close()
