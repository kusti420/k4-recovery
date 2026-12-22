"""K4 host companion, run by the lab lease holder in recovery before confirming install.
record SERIAL SHA OUT waits for a separate operator to start the install after READY.
check OUT runs offline under fair-run. Never sends input or starts an install.
"""
import json
from pathlib import Path
import re
import shutil
import sys
import time

sys.path.insert(0, str(Path.home() / "agents/hub"))
import try_recovery as tr

COUNT = 30000
HEADER = b"MINUIRAW 540 1200 1620 3 0\n"


def require(ok, msg):
    if not ok:
        raise ValueError(msg)


def record(serial, sha, out):
    require(serial in ("PHONE_C_SERIAL", "PHONE_B_SERIAL"), "leased white or broken lab device only")
    require(re.fullmatch("[a-f0-9]{8,40}", sha), "provide tested recovery commit")
    out.mkdir(mode=0o700, parents=True, exist_ok=False)
    disk = shutil.disk_usage(out)
    require(disk.used + COUNT * 2_000_000 < disk.total * 0.80 and disk.free > 64_000_000_000, "disk budget")
    adb = ["adb", "-s", serial]
    rc, _ = tr.sh(adb + ["shell", "test -x /system/bin/recovery && test -f /tmp/recovery.log"])
    require(rc == 0, "device must be in recovery")
    rc, msg = tr.sh(adb + ["shell", "test ! -e /tmp/flips.req && mkfifo /tmp/flips.fifo"])
    require(rc == 0, "capture busy or FIFO unavailable " + msg)
    log = tr.LogFollower(adb)
    reader = tr.StreamReader(adb, out)
    try:
        rc, msg = tr.sh(adb + ["shell", f"printf '{COUNT}\\nstream=/tmp/flips.fifo\\n' > /tmp/full.part && mv /tmp/full.part /tmp/flips.req"])
        require(rc == 0, msg)
        end = time.monotonic() + 15
        while not reader.rows and reader.t.is_alive() and time.monotonic() < end:
            time.sleep(.05)
        require(reader.rows, "no initial frame; do not start install")
        print("READY: recording before install", flush=True)
        reader.t.join(1800)
        log.t.join(5)
    finally:
        gone = log.gone
        timeout = reader.t.is_alive()
        if timeout:
            reader.p.kill()
            reader.t.join(5)
        log.stop()
        meta = dict(serial=serial, commit=sha, disconnect=gone, timeout=timeout,
                    error=reader.error, end=reader.end, arrivals=reader.arrive, rows=reader.rows,
                    log=log.lines)
        (out / "capture.json").write_text(json.dumps(meta))
    coverage(meta)


def coverage(meta):
    require(not (meta["timeout"] or meta["error"] or meta["end"]), "stream failed or exhausted")
    rows = [r.split() for r in meta["rows"]]
    arrivals = meta["arrivals"]
    require(len(rows) == len(arrivals) >= 4, "incomplete frames")
    require([int(r[0]) for r in rows] == list(range(len(rows))), "dropped or reordered flips")
    stamps = [int(r[1]) for r in rows]
    require(all(b > a for a, b in zip(stamps, stamps[1:])), "bad frame clock")
    require(stamps[-1] - stamps[0] >= 5000000, "short window")
    lines = meta["log"]
    def first(pattern):
        return next((t for t, line in lines if re.search(pattern, line)), None)
    start = first(r"Finding update package\.\.\.")
    installing = first(r"Installing update\.\.\.")
    done = first(r"time_total: \d+")
    reboot = first(tr.WINDOW_END)
    gone = meta["disconnect"]
    require(all([start, installing, done, reboot, gone]), "missing install, result, reboot or disconnect")
    result = next(i for i, (_, line) in enumerate(lines) if re.search(r"time_total: \d+", line))
    require(result > 0 and re.search(r"(?:^|\s)1\s*$", lines[result - 1][1]), "no successful install result")
    require(arrivals[0] < start <= installing <= done <= reboot <= gone, "late start or wrong log order")
    require(reboot <= arrivals[-1] <= gone and gone - arrivals[-1] <= 1, "tail missing")
    print(meta["serial"], meta["commit"], len(rows), "frames; inspect install result and reboot log")
    return rows, stamps


def band_returns(samples):
    # A page can replace the console for several flips, so three adjacent
    # frames never show A-B-A. Look for returns across the entire interruption.
    hits = set()
    for i in range(10):
        left = {}
        prev = None
        for stamp, name, bands in samples:
            color = bands[i]
            if color is None or color == prev:
                continue
            if prev is not None:
                left[prev] = (stamp, name)
            if color in left and stamp - left[color][0] <= 3000000:
                hits.add((left[color][1], name))
            prev = color
    return sorted(hits)


def bands(im):
    result = []
    for y in range(980, 1180, 20):
        count, color = max(im.crop((0, y, 540, y + 20)).getcolors(10800))
        result.append(color if count > 5400 else None)
    return result


def check(out):
    from PIL import Image
    import numpy as np
    meta = json.loads((out / "capture.json").read_text())
    rows, stamps = coverage(meta)
    samples = []
    batch, states, hits = [], [], []
    def sweep():
        for i, j, box in tr.fight_regions(batch):
            hits.append((offset + i, offset + j, box))
    offset = 0
    for row, stamp in zip(rows, stamps):
        name = f"{int(row[0]):04d}"
        raw, png = out / (name + ".raw"), out / (name + ".png")
        if raw.exists():
            data = raw.read_bytes()
            require(data.startswith(HEADER) and len(data) == len(HEADER) + 540 * 1200 * 3, "bad frame " + name)
            im = Image.frombytes("RGB", (540, 1200), data[len(HEADER):])
            tmp = png.with_suffix(".part")
            im.save(tmp, format="PNG", compress_level=1)
            tmp.replace(png)
            require(Image.open(png).tobytes() == im.tobytes(), "lossy conversion")
            raw.unlink()
        with Image.open(png) as im:
            require(im.size == (540, 1200) and im.mode == "RGB", "unexpected capture dimensions")
            samples.append((stamp, name, bands(im)))
            batch.append(np.asarray(im))
        states.extend(tr.frame_states(png, (stamp - stamps[0]) / 1e6))
        if len(batch) == 32:
            sweep()
            batch = batch[-3:]
            offset += 29
    if len(batch) >= 3:
        sweep()
    flips = tr.state_flip_checks(states, quiet=True)
    print("regions", len(set(hits)), hits[:6], "state flips", len(flips), flips[:6])
    returns = band_returns(samples)
    print("activity band returns", len(returns), returns)
    require(not hits and not flips and not returns, "possible screen fights; inspect flagged frames")


if __name__ == "__main__":
    if len(sys.argv) == 5 and sys.argv[1] == "record":
        record(sys.argv[2], sys.argv[3], Path(sys.argv[4]))
    elif len(sys.argv) == 3 and sys.argv[1] == "check":
        check(Path(sys.argv[2]))
    else:
        sys.exit(__doc__)
