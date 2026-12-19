"""Run only with an active white lease, Android booted. No partition access."""
from pathlib import Path
import subprocess as sp
import os, re, sys, tempfile, hashlib
root = Path(__file__).resolve().parents[2]
sys.path.insert(0,str(root/"tools"))
from harness_push import push
serial=os.environ.get("ANDROID_SERIAL") or sys.exit("set ANDROID_SERIAL to the leased phone")
def shell(cmd):
    return sp.check_output(["adb","-H","127.0.0.1","-P","5037","-s",serial,"shell",cmd],text=True,timeout=12).strip()
assert shell("getprop ro.product.device")=="a52sxq"
assert shell("getprop sys.boot_completed")=="1"
print(shell("getprop ro.lineage.version"))
remote=shell("mktemp -d /data/local/tmp/recovery-check.XXXXXXXX")
assert re.fullmatch(r"/data/local/tmp/recovery-check\.[A-Za-z0-9]+", remote)
try:
    with tempfile.TemporaryDirectory(dir=root/"tests") as temp:
        cxx=Path.home()/"Android/Sdk/ndk/27.2.12479018/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android35-clang++"
        for name in ("home","manual"):
            target=Path(temp)/name
            sp.run([cxx,"-static-libstdc++","-std=c++17",str(root/"tests/custom"/(name+".cpp")),"-o",target],check=True)
            push(serial,target,remote+"/"+name,remote)
            assert shell("cd "+remote+" && chmod 700 "+name+" && ./"+name+" && echo passed")=="passed"
            print(name,"passed on white")
        source=root/"res-xxhdpi/images/custom_tiles.png"
        push(serial,source,remote+"/tiles.png",remote)
        assert shell("sha256sum "+remote+"/tiles.png").split()[0]==hashlib.sha256(source.read_bytes()).hexdigest()
        print(shell("cat "+remote+"/harness.progress"))
finally:
    shell("rm -rf "+remote)
    assert shell("test ! -e "+remote+" && echo clean")=="clean"
