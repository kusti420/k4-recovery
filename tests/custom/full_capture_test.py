"""Offline controls. No adb session and no real device evidence."""
from pathlib import Path
import copy
import json
import runpy
import tempfile

api = runpy.run_path(str(Path(__file__).with_name("full_capture.py")))
n = 35
meta = dict(serial="fixture", commit="fixture", disconnect=17, timeout=False, error="", end="",
            arrivals=[10 + i / 5 for i in range(n)], rows=[f"{i:04d} {i*200000} 20 0" for i in range(n)],
            log=[[11, "Finding update package..."], [12, "Installing update..."],
                 [15, "1"], [15, "time_total: 3"], [16, "Rebooting..."]])


def rejects(f, text):
    try:
        f()
    except ValueError as exc:
        assert text in str(exc), exc
        return
    raise AssertionError("accepted " + text)


accepted = []
for key, value, reason in [
    ("timeout", True, "failed"), ("end", "cap", "exhausted"), ("error", "truncated", "failed"),
    ("log", meta["log"][:-1] + [[16.95, "Rebooting..."]], "tail"),
    ("arrivals", meta["arrivals"][:-1] + [17.8], "tail"),
    ("disconnect", None, "missing"), ("disconnect", 30, "tail"), ("log", meta["log"][1:], "missing"),
    ("log", [[9, "Finding update package..."]] + meta["log"][1:], "late start"),
    ("log", meta["log"][:2] + [[15, "0"]] + meta["log"][3:], "successful"),
    ("rows", [meta["rows"][1]] + meta["rows"][1:], "dropped")]:
    bad = copy.deepcopy(meta)
    bad[key] = value
    try:
        rejects(lambda: api["coverage"](bad), reason)
    except AssertionError as error:
        accepted.append((key, str(error)))
assert not accepted, accepted

with tempfile.TemporaryDirectory(dir=Path.home() / "agents") as d:
    out = Path(d)
    (out / "capture.json").write_text(json.dumps(meta))
    for i in range(n):
        (out / f"{i:04d}.raw").write_bytes(api["HEADER"] + bytes(540 * 1200 * 3))
    api["check"](out)
    # Across a batch boundary. The 48px flash is too small to change a whole band reliably.
    from PIL import Image
    im = Image.open(out / "0032.png")
    im.paste("white", (200, 300, 248, 348))
    im.save(out / "0032.png")
    rejects(lambda: api["check"](out), "screen fights")
print("PASS clean control, 11 bad windows, batch boundary flash")

# Mock only transport. An unlocked recovery can report "device" in adb and
# lack ro.bootmode. Check the recovery executable and live log directly.
from types import SimpleNamespace
from unittest.mock import patch
tr = api["tr"]
def shell(cmd):
    assert cmd[:4] == ["adb", "-s", "PHONE_C_SERIAL", "shell"]
    if "bootmode" in cmd[4]:
        return 0, "unknown"
    assert any(x in cmd[4] for x in ("test -x /system/bin/recovery", "mkfifo", "30000"))
    return 0, ""


thread = SimpleNamespace(join=lambda _: None, is_alive=lambda: False)
reader = SimpleNamespace(t=thread, rows=meta["rows"], arrive=meta["arrivals"], end="", error="")
log = SimpleNamespace(t=thread, lines=meta["log"], gone=meta["disconnect"], stop=lambda: None)
with tempfile.TemporaryDirectory(dir=Path.home() / "agents") as d, \
     patch.object(tr, "sh", shell), patch.object(tr, "LogFollower", return_value=log), \
     patch.object(tr, "StreamReader", return_value=reader), \
     patch.object(api["shutil"], "disk_usage", return_value=SimpleNamespace(
         used=0, free=10**12, total=10**12)):
    dest = Path(d) / "record"
    api["record"]("PHONE_C_SERIAL", "12345678", dest)
    assert json.loads((dest / "capture.json").read_text())["rows"] == meta["rows"]
print("PASS simulated recorder")

for dwell in range(1, 21):
    samples = [(i * 40000, i, [c] * 10) for i, c in enumerate([0] + [1] * dwell + [0])]
    assert api["band_returns"](samples) == [(1, dwell + 1)]
    assert not api["band_returns"](samples[:-1])
    assert not api["band_returns"](samples[:-1] + [(4000000, dwell + 1, [0] * 10)])
print("PASS multi-frame returns and stable transitions")
