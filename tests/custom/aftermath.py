"""Model the One UI RecoverySystem cache sweep and inventory Android-owned paths.

Run with --smali path/to/android/os/RecoverySystem.smali to verify the exact
decoded framework method. The offline standalone mode needs no Android tree.
"""
import argparse
import hashlib
from pathlib import Path
import re
import shutil
import tempfile


def aftermath(cache: Path):
    """Successful handleAftermath cache cleanup on a disposable host fixture."""
    directory = cache / "recovery"
    if not directory.exists():
        return
    if directory.is_symlink() or cache.is_symlink() or cache.resolve() == Path("/cache"):
        raise ValueError("expected disposable cache")
    # Consumed separately before the last_* prefix check.
    (directory / "last_recovery_mode").unlink(missing_ok=True)
    keep = {"command", "rescueparty_log"}
    if (directory / "block.map").exists():
        keep.update(("block.map", "uncrypt_file"))
    for entry in directory.iterdir():
        if entry.name.startswith("last_") or entry.name in keep:
            continue
        if entry.is_symlink() or not entry.is_dir():
            entry.unlink()
        else:
            shutil.rmtree(entry)


def verify_smali(path):
    text = path.read_text()
    method = re.search(
        r"^\.method [^\n]* handleAftermath\(.*?^\.end method\n", text, re.M | re.S)
    if not method or hashlib.sha256(method[0].encode()).hexdigest() != (
            "dcb2fbd5aeeac5f7d95bdab14b821f94c68b45001785de3bce82d0f12ce71d4c"):
        raise ValueError("handleAftermath changed, review exceptions and deletion logic")
    for literal in ("/cache/recovery", "command", "rescueparty_log", "block.map", "uncrypt_file"):
        if '"' + literal + '"' not in text:
            raise ValueError("framework path changed: " + literal)


# Include OTA inputs as well as outputs. last_log and last_kmsg also rotate
# through numbered suffixes. Wipe restores existing last_* and log entries.
KNOWN = set("command block.map uncrypt_status uncrypt_file log last_install "
            "last_locale last_command last_kmsg last_log".split())


# Treat new references to the directory itself as review points too. A
# caller can construct a child path at runtime without a complete literal.
DIRECTORY_USERS = {
    "paths.cpp": ('kDefaultCacheLogDirectory[] =', 'kDefaultStashDirectoryBase[] ='),
    "logging.cpp": ('CACHE_LOG_DIR =',),
    "choice_store.h": ('old = root +',),  # read and migrate old choices
    "custom_settings_page.h": ('mkdir(', 'SaveLogInto("/tmp/recovery.log",'),
    "screen_ui.cpp": ('mkdir(',),
}


def inventory(root):
    found = set()
    for path in root.rglob("*"):
        rel = path.relative_to(root)
        if rel.parts[0] in ("tests", ".git") or path.suffix not in (
                ".c", ".cpp", ".cc", ".h", ".hpp", ".inc", ".rc", ".sh", ".rs", ".java", ".py"):
            continue
        code = "\n".join(line for line in path.read_text().splitlines()
                         if not line.lstrip().startswith(("//", "*", "/*", "# ")))
        text = re.sub(r'"\s*(?:\+\s*)?"', '', code)
        for line in text.splitlines():
            if '"/cache/recovery"' in line and not any(
                    prefix in line for prefix in DIRECTORY_USERS.get(path.name, ())):
                found.add(f"unreviewed directory use in {rel}")
        for match in re.finditer(r'/cache/recovery/([^"\s\x27]*)', text):
            found.add(match[1].rstrip(".,;:"))
        if 'SaveLogInto("/tmp/recovery.log", "/cache/recovery"' in text:
            header = path.with_name("custom_settings.h").read_text()
            name = re.search(r'kLogName = "([^"]+)"', header)[1]
            found.update((name, ".k4.XXXXXX" if (path.parent / "choice_store.h").exists() else name + ".tmp"))
    return found


def check(root):
    with tempfile.TemporaryDirectory() as work:
        source = Path(work) / "new.cpp"
        source.write_text('save("/cache/recovery/new");\nsave("/cache/recovery" + "/second");'
                          '\nsave("/cache/recovery", name);')
        if inventory(Path(work)) != {"new", "second", "unreviewed directory use in new.cpp"}:
            raise AssertionError("missed planted cache writers")
    found = inventory(root)
    print("/cache/recovery paths including inputs and outputs:", sorted(found),
          "plus last_log.N and last_kmsg.N", flush=True)
    allowed = KNOWN | {"k4-recovery.log", "k4-recovery.log.tmp", ".k4.XXXXXX"}
    for mapped in (False, True):
        with tempfile.TemporaryDirectory() as work:
            cache = Path(work)
            old = cache / "recovery"
            old.mkdir()
            names = (found | {"rescueparty_log", "last_recovery_mode", "last_kmsg.3",
                              "last_log.1", "last_unknown", "uncrypt_file"}) - {"block.map"}
            if mapped:
                names.add("block.map")
            for name in names:
                if Path(name).name == name and name not in ("", ".", "..", "themes"):
                    (old / name).write_text("saved")
            extra = old / "themes" / "example"
            extra.mkdir(parents=True)
            (extra / "asset").touch()
            aftermath(cache)
            expected = {"command", "rescueparty_log", "last_kmsg.3", "last_log.1",
                        "last_unknown", "last_command", "last_install", "last_locale",
                        "last_kmsg", "last_log"}
            if mapped:
                expected.update(("uncrypt_file", "block.map"))
            actual = {entry.name for entry in old.iterdir()}
            if actual != expected:
                raise AssertionError(actual ^ expected)
            if found - allowed:
                raise AssertionError("unreviewed paths subject to Android cleanup: "
                                     + str(sorted(found - allowed)))
    print("Both cache sweeps passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--smali", type=Path)
    parser.add_argument("--tree", type=Path, default=Path(__file__).resolve().parents[2])
    args = parser.parse_args()
    if args.smali:
        verify_smali(args.smali)
    check(args.tree)
