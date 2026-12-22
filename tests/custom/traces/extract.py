#!/usr/bin/env python3
"""Turn a real install's recovery log into a replayable UI trace.

  extract.py LOG [UPDATER_SCRIPT] > NAME.trace

A trace lists, with the install's own timing, every call that moves what the
Activity panel and the install page show: the recovery's own steps
(SetBackground, SetProgressType, ShowProgress of the verification scope,
verifier SetProgress, sideload status writes) and the update-binary's command
stream (progress, set_progress, ui_print). tests/custom/replay.cpp feeds it to
the real Activity and arbiter code.

Two sources for the update-binary's progress commands:
- "I:ui-trace: <command> <args>" lines (install.cpp logs every progress,
  set_progress, wipe_cache and clear_display it reads, since tools-replay):
  taken as they are; the trace is "recorded".
- Older logs have none. Then the progress calls are rebuilt from the package's
  updater-script (show_progress/set_progress in script order, anchored to the
  ui_print lines the log shows) and block_image_update's set_progress from the
  "writing N blocks" / "zeroing N blocks" / "wrote X blocks; expected X" lines
  (blockimg emits one set_progress per command). The trace says "reconstructed".

Sanitised: no serials, no /home paths, no file names beyond the zip's base name.
"""
import re
import sys

TS = re.compile(r"^\[\s*(\d+\.\d+)\]\s?(.*)$")


def clean(text):
    text = re.sub(r"/home/[^ ]*", "<host-path>", text)
    text = re.sub(r"\bR5C[A-Z0-9]{8}\b", "<serial>", text)
    text = re.sub(r"/data/media/0/[^ ]*/", "/sdcard/", text)
    return text.replace("\t", " ").rstrip()


def script_statements(path):
    """Top-level updater-script statements we care about, in order:
    ('ui', text, conditional) / ('progress', frac, secs) / ('set', frac) / ('biu', partition) / ('other',)."""
    out = []
    depth = 0
    for raw in open(path, encoding="utf-8", errors="replace"):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        cond = depth > 0
        m = re.match(r'ui_print\("(.*)"\);?$', line)
        if m:
            out.append(("ui", m.group(1).replace('\\"', '"').replace("\\\\", "\\"), cond))
        elif re.match(r"show_progress\(", line):
            a = re.findall(r"[\d.]+", line)
            out.append(("progress", float(a[0]), int(float(a[1]))))
        elif re.match(r"set_progress\(", line):
            out.append(("set", float(re.findall(r"[\d.]+", line)[0])))
        elif line.startswith("block_image_update("):
            out.append(("biu", re.search(r'map_partition\("(\w+)"\)', line).group(1)))
        else:
            out.append(("other",))
        if re.match(r"^if\b", line) or line.endswith(") || (") or line.endswith("|| ("):
            depth += 1
        if line.startswith("endif") or line in (");", ")"):
            depth = max(0, depth - 1)
    return out


def main():
    log = [(float(m.group(1)), m.group(2)) for m in (TS.match(l.rstrip("\n")) for l in
           open(sys.argv[1], encoding="utf-8", errors="replace")) if m]
    script = script_statements(sys.argv[2]) if len(sys.argv) > 2 else []
    recorded = any("I:ui-trace: " in text for _, text in log)
    ev = []  # (t, line)
    pkg = "package.zip"

    # Recovery-side steps (install.cpp VerifyAndInstallPackage, fuse_sideload, InstallPackage).
    for t, text in log:
        m = re.match(r"I:Installing package (\S+)", text)
        if m:
            pkg = m.group(1).rsplit("/", 1)[-1]
            ev.append((t, "mark install_start"))
            ev.append((t + 0.0005, "side Clear"))
            ev.append((t + 0.001, "fuse start package.zip"))
        if text.startswith("Supported API"):
            ev.append((t, "ui Print " + text))
        if text.startswith("Finding update package"):
            ev.append((t, "ui InstallStatus " + text))
        if text.startswith("I:Update package id:"):
            ev.append((t + 0.001, "ui SetBackground INSTALLING_UPDATE"))
            ev.append((t + 0.002, "ui SetProgressType DETERMINATE"))
            ev.append((t + 0.003, "ui ShowProgress 0.25 60"))
            verify_from = t
        if text.startswith("Verifying update package"):
            ev.append((t, "ui InstallStatus " + text))
        m = re.match(r"Update package verification took", text)
        if m:
            # The verifier reports the hashed fraction (otautil/verifier.cpp) and the
            # fuse provider the distinct bytes fetched: linear over the verification.
            n = 40
            for i in range(1, n + 1):
                tt = verify_from + (t - verify_from) * i / n
                ev.append((tt, "pkg SetProgress %.4f" % (i / n)))
                # The fuse provider (fuse_sideload.cpp, another process) fetches each block the
                # verifier reads for the first time and reports it (background writer).
                ev.append((tt + 0.0005, "fuse read %.4f %.4f" % ((i - 1) / n, i / n)))
        if text.startswith("Installing update..."):
            ev.append((t, "ui InstallStatus Installing update..."))
            ev.append((t, "mark updater_start"))
        m = re.match(r"I:ui-trace: (\S+) ?(.*)", text)
        if m:
            ev.append((t, "upd %s %s" % (m.group(1), m.group(2))))
        if text.startswith("W:failed to read uncrypt status") or text.startswith("I:current maximum temperature") and any(
                e[1] == "mark updater_end" for e in ev):
            pass
        if re.match(r"time_total: ", text):
            pass

    # The updater's stream: ui_print lines are in the log (stdout copy of PrintOnScreenOnly).
    start = next((t for t, l in ev if l == "mark updater_start"), None)
    end = None
    for t, text in log:
        if text.startswith("W:failed to read uncrypt status") or text.startswith("I:/sideload/package.zip") or (
                start is not None and t > start and re.match(r"(Installation aborted|E:Error in )", text)):
            end = t
            break
    if start is None or end is None:
        sys.exit("no install start/end in this log")
    body = [(t, x) for t, x in log if start < t < end]

    if not recorded:
        if not script:
            sys.exit("this log has no ui-trace lines: give the package's updater-script")
        # Anchor each script ui_print to the log line that printed it, in order.
        si = 0
        anchors = []  # (script index, t)
        for t, text in body:
            for j in range(si, len(script)):
                s = script[j]
                if s[0] == "ui" and s[1].strip() and text.strip() == s[1].strip():
                    anchors.append((j, t))
                    si = j + 1
                    break
        anchored = dict(anchors)
        # Progress statements: right after a ui_print (nothing else between) at that time;
        # otherwise just before the next anchored ui_print.
        last_ui_t, clean_after_ui = None, False
        pending = []
        biu = {}
        for j, s in enumerate(script):
            if s[0] == "ui":
                if j in anchored:
                    for p in pending:
                        ev.append((anchored[j] - 0.002, p))
                    pending = []
                    last_ui_t, clean_after_ui = anchored[j], True
                continue
            if s[0] in ("progress", "set"):
                line = "upd progress %g %d" % (s[1], s[2]) if s[0] == "progress" else "upd set_progress %g" % s[1]
                if clean_after_ui and last_ui_t is not None:
                    ev.append((last_ui_t + 0.001, line))
                else:
                    pending.append(line)
                continue
            if s[0] == "biu":
                biu[s[1]] = last_ui_t
            clean_after_ui = False
        for p in pending:
            ev.append((end - 0.01, p))
        # block_image_update: one set_progress per transfer command.
        part = None
        cmds = []
        for t, text in body:
            m = re.match(r"Patching (\w+) image unconditionally", text)
            if m:
                part, cmds = m.group(1), []
                continue
            m = re.match(r"\s*(writing|zeroing) (\d+) blocks", text)
            if m and part:
                cmds.append((t, int(m.group(2))))
                continue
            m = re.match(r"wrote (\d+) blocks; expected (\d+)", text)
            if m and part:
                total = int(m.group(2))
                done = 0
                last = -1
                for tt, n in cmds:
                    done += n
                    f = round(min(done, total) / total, 4)
                    if f != last:
                        ev.append((tt + 0.0001, "upd set_progress %.4f" % f))
                        last = f
                if last != 1.0:
                    ev.append((t, "upd set_progress 1.0000"))
                part = None

    # The updater's own stdout (blockimg, dd, bionic) reaches the log but not the
    # screen; only ui_print commands do.
    internal = re.compile(r"\s*(erasing|writing|zeroing) \d+ blocks|\d+\+\d+ records (in|out)|\d+ bytes \(|__bionic_|"
                          r"End reached \(|ERROR: +recovery: \[liblp\]|\s*\d+ \S+ blocks")
    for t, text in body:
        if recorded or internal.match(text):
            continue
        # Every printed line (the console copy of ui_print and the recovery's prints).
        if text.startswith(("I:", "W:", "E:", "[lib", "about to run program", "aroma/s:", "SELinux", "unknown fuse",
                            "performing update", "blockimg version", "maximum stash", "creating stash", "deleting stash",
                            "stashed ", "max alloc", "Wrote updated marker", "\t")) or re.match(
                                r"\s*(writing|zeroing) \d+ blocks|wrote \d+ blocks|\d+ bytes free|/cache/recovery/last_command",
                                text):
            continue
        ev.append((t, "upd ui_print " + clean(text)))
    if recorded:
        for t, text in body:
            if not text.startswith(("I:", "W:", "E:", "[lib", "about to run program", "aroma/s:")) and not internal.match(text):
                ev.append((t, "upd ui_print " + clean(text)))
    ok = not any(re.match(r"(Installation aborted|E:Error in )", x) for _, x in log if x)
    ev.append((end, "side %s 0 0 %s" % ("Done" if ok else "Failed", "package.zip")))
    ev.append((end + 0.001, "mark install_end"))
    if ok:
        ev.append((end + 0.002, "ui ShowText 0"))
    # recovery.cpp: a command-file install that succeeded turns the text off and reboots
    # (about half a second later in the log); hold the end for 6 s of screen.
    ev.append((end + 6.0, "mark hold"))
    ev.sort(key=lambda e: e[0])
    t0 = ev[0][0]
    print("# trace v1: %s" % ("recorded (ui-trace lines)" if recorded else "reconstructed from the log's ui_print and "
                             "blockimg lines plus the package's updater-script"))
    print("# package %s; times in seconds from the first event" % clean(pkg))
    for t, line in ev:
        print("%.4f %s" % (t - t0, clean(line)))


if __name__ == "__main__":
    main()
