"""Host proof of build selection. Never invokes Soong."""
from pathlib import Path
import json
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
ui = root / "recovery_ui"
bp = (ui / "Android.bp").read_text()
assert 'cflags: select(soong_config_variable("k4_recovery", "owner_brutalist"), {' in bp
assert bp.count('"-DK4_OWNER_BRUTALIST"') == 1
assert 'true: ["-DK4_OWNER_BRUTALIST"],\n        default: [],' in bp
assert '$(call soong_config_set_bool,k4_recovery,owner_brutalist,true)' in (ui / "owner.mk").read_text()

def check(mode, valid, variables=None, **extra):
    cmd = ["bash", "-ec", 'source "$1" "$2"; printf "%s" "${ANDROID_BUILDSPEC-}"', "_",
           str(ui / "theme_build.sh"), mode]
    if variables is not None:
        cmd[2] = 'source "$1" "$2"; check_theme_config "$3"'
        cmd.append(str(variables))
    result = subprocess.run(cmd, env={"PATH": os.environ["PATH"], **extra}, capture_output=True, text=True)
    assert result.returncode == (0 if valid else 1), (mode, extra, result)
    if valid and variables is None:
        assert result.stdout == ("bootable/recovery/recovery_ui/owner.mk" if mode == "--owner" else "")

with tempfile.TemporaryDirectory() as work:
    os.chdir(work)
    Path("bootable").mkdir()
    Path("bootable/recovery").symlink_to(root)
    check("--owner", True)
    check("--release", True)
    check("--typo", False)
    check("--release", False, ANDROID_BUILDSPEC="bootable/recovery/recovery_ui/owner.mk")
    check("--release", False, K4_OWNER_BRUTALIST="1")
    path = Path("soong.variables")
    for owner in (False, True):
        vendor = {"k4_recovery": {"owner_brutalist": "true"}} if owner else {}
        path.write_text(json.dumps({"VendorVars": vendor}))
        check("--owner", owner, path)
        check("--release", not owner, path)
print("Owner and public Soong settings, inherited flags and stale product controls passed")
