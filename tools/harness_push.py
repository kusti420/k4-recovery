#!/usr/bin/env python3
"""Stream to an exact, new recovery path. Requires a leased device and full ADB shell."""
import argparse
import hashlib
import os
from pathlib import Path, PurePosixPath
import re
import secrets
import select
from shlex import quote
import subprocess
import sys
import time


def push(serial, source, destination, status_dir="/tmp"):
    path = PurePosixPath(destination)
    if not path.is_absolute() or not path.name or ".." in path.parts or destination.endswith("/"):
        raise ValueError("Provide an absolute destination filename")
    if not source.is_file() or source.stat().st_size == 0:
        raise ValueError("Source must be a non-empty regular file")
    adb = ["adb", "-s", serial, "shell", "-T"]
    token = secrets.token_hex(12)
    tmp = quote(str(path.parent / (".harness-" + token)))
    dest = quote(str(path))
    name = re.sub("[^A-Za-z0-9._-]", "_", path.name)[:64]
    if not re.fullmatch(r"/tmp|/data/local/tmp/recovery-check\.[A-Za-z0-9]+", status_dir):
        raise ValueError("Invalid status directory")
    progress = status_dir + "/harness.progress"
    scratch = progress + "." + token
    total = source.stat().st_size
    sent = 0

    def shell(cmd, timeout=10):
        return subprocess.check_output(adb + [cmd], stdin=subprocess.DEVNULL, timeout=timeout)

    def publish(state):
        percent = 100 if state == "Done" else min(99, sent * 100 // total)
        line = f"{percent} {sent} {total} {state} {name}"
        shell(f"ts=$(date +%s) && echo \"$ts {line}\" > {scratch} && mv -f {scratch} {progress}")
        print(line, flush=True)

    # Keep one writer per recovery. A dropped connection leaves a visible lock
    # until recovery restarts, so a second writer cannot race a stalled one.
    lock = status_dir + "/harness.lock"
    shell(f"test ! -e {dest} && test ! -L {dest} && mkdir {lock}")
    committed = False
    try:
        publish("Running")
        digest = hashlib.sha256()
        last = time.monotonic()
        with source.open("rb") as src, subprocess.Popen(
            adb + [f"cat > {tmp}"], stdin=subprocess.PIPE, bufsize=0
        ) as proc:
            try:
                fd = proc.stdin.fileno()
                os.set_blocking(fd, False)
                while chunk := src.read(1024 * 1024):
                    digest.update(chunk)
                    view = memoryview(chunk)
                    while view:
                        if not select.select([], [fd], [], 30)[1]:
                            raise TimeoutError("ADB stopped accepting data")
                        count = os.write(fd, view)
                        sent += count
                        view = view[count:]
                        if time.monotonic() - last >= 0.75:
                            publish("Running")
                            last = time.monotonic()
                proc.stdin.close()
                if proc.wait(timeout=60) or sent != total:
                    raise OSError("Transfer incomplete or source size changed")
            except BaseException:
                proc.kill()
                raise
        publish("Verifying")
        with subprocess.Popen(adb + [f"sha256sum {tmp}"], stdin=subprocess.DEVNULL,
                              stdout=subprocess.PIPE) as verifier:
            deadline = time.monotonic() + 900
            try:
                while True:
                    try:
                        fields = verifier.communicate(timeout=3)[0].split()
                        if verifier.returncode:
                            raise OSError("Remote checksum failed")
                        break
                    except subprocess.TimeoutExpired:
                        if time.monotonic() > deadline:
                            raise TimeoutError("Remote checksum timed out")
                        publish("Verifying")
            except BaseException:
                verifier.kill()
                raise
        if not fields or fields[0] != digest.hexdigest().encode():
            raise OSError("Checksum mismatch")
        # Hard link atomically fails if another writer created the destination.
        shell(f"ln -T {tmp} {dest}")
        committed = True
        publish("Done")
    except BaseException:
        if committed:
            print("File committed but final status unavailable", file=sys.stderr)
        else:
            try:
                publish("Failed")
            except (OSError, subprocess.SubprocessError):
                print("Device unreachable, progress may be stale", file=sys.stderr)
        raise
    finally:
        try:
            shell(f"rm -f {tmp} {scratch} && rmdir {lock}")
        except (OSError, subprocess.SubprocessError):
            print(f"Check temporary file {tmp} and lock {lock}", file=sys.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("-s", required=True, metavar="SERIAL")
    parser.add_argument("source", type=Path)
    parser.add_argument("destination")
    args = parser.parse_args()
    try:
        push(args.s, args.source, args.destination)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
