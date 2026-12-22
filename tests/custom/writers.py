#!/usr/bin/env python3
"""One writer per state file the screen reads (owner, 2026-12-19: the Activity
slab flickered at the end of storage installs because fuse_sideload.cpp's
report_received and install.cpp both write /tmp/sideload.progress, and no check
listed who writes what the panel shows).

For every file the UI reads state from, list every place in the tree (and in the
patched adbd of the platform, when it is there) that writes it: a write call on a
line that names the path, a constant bound to the path, or the file's own write
API (sideload_status::Write/Clear). Writers are counted per source file. More
than one writer fails unless ALLOW names that exact set with a reason.

  writers.py [TREE] [--extra DIR ...]   exit 1 on an unexplained second writer
  writers.py --selftest                 a planted second writer must be found
"""
import os
import re
import sys

# What the UI reads (recovery_ui/dashboard.inc, custom_home.h, data_lock.h, ...).
STATE = {
    "/tmp/sideload.progress": {"api": [r"sideload_status::(Write|Clear)\s*\("]},
    "/tmp/harness.progress": {},
    "/tmp/adb.progress": {},
    "/tmp/automount.status": {},
    "/tmp/data.locked": {},
    "/tmp/terminal.txt": {},
}
# Sets of writers that are known and explained: {path: (frozenset(files), reason)}.
ALLOW = {
    "/tmp/automount.status": (frozenset({"recovery.cpp", "data_decrypt.cpp"}),
                              "sequential in the one recovery process: automount (recovery.cpp) runs the decrypt "
                              "step (data_decrypt.cpp) and waits for it; never two at once"),
    "/tmp/sideload.progress": (frozenset({"fuse_sideload.cpp", "adb_install.cpp", "install.cpp"}),
                               "one adb sideload session: adb_install.cpp writes Waiting before the PC sends and "
                               "Failed/clears after; its fuse server writes Receiving only while serving a REMOTE "
                               "package (ReportsReceiving); install.cpp only removes an old Done/Failed before a new "
                               "install. Results live in the operation machine, not this file (2026-12-20: the "
                               "storage-install Receiving and install.cpp's Done fought over it)"),
}
WRITE = re.compile(r"WriteStringToFile|O_WRONLY|O_RDWR|O_CREAT|fopen\s*\([^)]*\"[wa]|ofstream|\brename\s*\(|"
                   r"\bunlink\s*\(|\bremove\s*\(|open\([^)]*['\"][wa]['\"]|write_text|write_bytes|[\"']push[\"']|\bmv\s|echo[^;]*>")
SHELL_WRITE = re.compile(r">>?\s*\S|\badb\b.*\bpush\b")
SRC = (".cpp", ".cc", ".c", ".h", ".inc", ".py", ".sh", ".rc")
SKIP_DIRS = {".git", "tests", "out", "testdata", "fuzz"}


def sources(roots):
    for root in roots:
        for d, dirs, files in os.walk(root):
            dirs[:] = [x for x in dirs if x not in SKIP_DIRS]
            for f in files:
                if f.endswith(SRC):
                    yield os.path.join(d, f)


def writers(roots):
    found = {p: {} for p in STATE}
    texts = {}
    for f in sources(roots):
        try:
            texts[f] = open(f, encoding="utf-8", errors="replace").read().split("\n")
        except OSError:
            continue
    for path, spec in STATE.items():
        base = os.path.basename(path)
        # Names bound to the path: constants (kName) everywhere, other names only in their own file and
        # the lines after the binding (a local "path" is not every "path" of the tree).
        consts, local = set(), {}
        bind = re.compile(r"(\w+)\s*(?:\[\])?\s*=\s*[^;=]*[\"']/?[^\"']*" + re.escape(base) + r"[\"']")
        for f, lines in texts.items():
            for i, l in enumerate(lines):
                m = bind.search(l)
                if m:
                    (consts.add(m.group(1)) if re.match(r"k[A-Z]", m.group(1))
                     else local.setdefault(f, []).append((i, m.group(1))))
        def named(f, i, code):
            if base in code or any(re.search(r"\b%s\b" % re.escape(n), code) for n in consts):
                return True
            return any(i0 <= i <= i0 + 15 and re.search(r"\b%s\b" % re.escape(n), code) for i0, n in local.get(f, []))
        api = [re.compile(a) for a in spec.get("api", [])]
        for f, lines in texts.items():
            rel = os.path.relpath(f, roots[0]) if f.startswith(roots[0]) else f
            defines_api = any(re.search(r"inline\s+\w+\s+(Write|Clear)\s*\(", l) for l in lines) and \
                any(base in l for l in lines)
            for i, l in enumerate(lines):
                code = l.split("//")[0] if not f.endswith((".py", ".sh", ".rc")) else l.split("#")[0]
                hit = any(a.search(code) for a in api) and not defines_api
                if not hit and named(f, i, code) and not bind.search(code):
                    window = " ".join(x.split("//")[0] for x in lines[i:i + 3])
                    shell = f.endswith((".sh", ".rc"))
                    hit = bool(WRITE.search(window) or (shell and SHELL_WRITE.search(code))) and \
                        not re.search(r"Read\w*\(|access\(|O_RDONLY", code)
                if hit:
                    found[path].setdefault(os.path.basename(rel) if rel.count("/") == 0 else rel, []).append(i + 1)
    return found


# /tmp files the UI names that are no shown state: requests it consumes, logs with many writers by design.
NOT_STATE = {"/tmp/recovery.log": "the log: every process appends, the console shows it as a log",
             "/tmp/screenshot.req": "a request the UI consumes (it is the only reader and deleter)",
             "/tmp/ui.req": "lab-only snapshot request consumed by the renderer",
             "/tmp/ui.json": "atomic snapshot sent to the lab host, never read to draw a frame",
             "/tmp/flips.req": "a request the UI consumes"}


def unlisted(root):
    """/tmp files named in recovery_ui that neither STATE nor NOT_STATE covers: a new state file must be listed."""
    seen = set()
    for f in sources([os.path.join(root, "recovery_ui")]):
        for m in re.finditer(r"\"(/tmp/[\w./-]+|/[\w-]+\.(?:progress|status))\"", open(f, errors="replace").read()):
            p = m.group(1) if m.group(1).startswith("/tmp/") else "/tmp" + m.group(1)
            if p not in STATE and p not in NOT_STATE and not p.endswith("/"):
                seen.add((p, os.path.relpath(f, root)))
    return sorted(seen)


def check(roots, quiet=False):
    bad = 0
    for p, f in unlisted(roots[0]) if os.path.isdir(os.path.join(roots[0], "recovery_ui")) else []:
        bad += 1
        print(f"FAIL {p}: read by {f} but not in writers.py STATE (list it, or NOT_STATE with a reason)", file=sys.stderr)
    for path, w in writers(roots).items():
        files = sorted(w)
        short = frozenset(os.path.basename(x) for x in files)
        allowed = ALLOW.get(path)
        ok = len(files) <= 1 or (allowed and short == allowed[0])
        if not ok:
            bad += 1
        if not quiet:
            desc = ", ".join(f"{f}:{','.join(map(str, w[f][:4]))}" for f in files) or "none in the tree"
            tag = "ok  " if ok else "FAIL"
            why = f"  (allowed: {allowed[1]})" if ok and len(files) > 1 else ""
            print(f"{tag} {path}: {len(files)} writer(s): {desc}{why}", file=sys.stderr if not ok else sys.stdout)
    return bad


def selftest():
    import tempfile
    with tempfile.TemporaryDirectory() as d:
        open(os.path.join(d, "a.cpp"), "w").write('void f(){ sideload_status::Write(s); }\n')
        open(os.path.join(d, "b.cpp"), "w").write('static constexpr const char* kT = "/tmp/terminal.txt";\n'
                                                   'void g(){ int fd = open(kT, O_WRONLY | O_CREAT, 0600); }\n')
        assert check([d], quiet=True) == 0, "one writer each must pass"
        open(os.path.join(d, "c.cpp"), "w").write('void h(){ sideload_status::Clear(); }\n')
        open(os.path.join(d, "e.py"), "w").write('open("/tmp/terminal.txt", "w").write("x")\n')
        open(os.path.join(d, "r.cpp"), "w").write('void r(){ ReadFileToString("/tmp/terminal.txt", &s); }\n')
        assert check([d], quiet=True) == 2, "planted second writers must fail (and a reader is no writer)"
    print("PASS writers self-test: a planted second writer is found, a reader is not one")


if __name__ == "__main__":
    a = sys.argv[1:]
    if a[:1] == ["--selftest"]:
        selftest()
        sys.exit(0)
    extra = [a[i + 1] for i, x in enumerate(a) if x == "--extra"]
    rest = [x for i, x in enumerate(a) if x != "--extra" and (i == 0 or a[i - 1] != "--extra")]
    root = os.path.abspath(rest[0] if rest else ".")
    roots = [root] + [os.path.abspath(e) for e in extra if os.path.isdir(e)]
    sys.exit(1 if check(roots) else 0)
