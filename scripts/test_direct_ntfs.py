"""Run only on new temporary regular files. Requires Linux, GCC and ntfs-3g tools."""
from pathlib import Path
import subprocess
import tempfile
import shutil
import struct

root = Path(__file__).resolve().parents[1]


def run(*args):
    subprocess.run(args, check=True)


def dirty_flag(image):
    # Change only the disposable mkntfs fixture's resident $Volume flags.
    with image.open("r+b") as f:
        boot = f.read(512)
        cluster = boot[13] * 512
        offset = struct.unpack_from("<Q", boot, 48)[0] * cluster + 3 * 1024
        f.seek(offset)
        record = f.read(1024)
        assert record[:4] == b"FILE"
        p = struct.unpack_from("<H", record, 20)[0]
        while p < 1016:
            kind, size = struct.unpack_from("<II", record, p)
            if kind == 0x70:
                f.seek(offset + p + struct.unpack_from("<H", record, p + 20)[0] + 10)
                f.write(b"\x01\x00")
                return
            assert size and kind != 0xffffffff
            p += size
        raise ValueError("Missing volume information")


with tempfile.TemporaryDirectory() as temp:
    t = Path(temp)
    exe = t / "check"
    src = root / "src/filesystems/ntfs3g"
    run("gcc", "-std=gnu11", "-g", "-ffunction-sections", "-fdata-sections",
        "-Wl,--gc-sections", "-Wno-address-of-packed-member", "-fsanitize=address",
        "-no-pie", root / "test/native/nt_volume_test.c", *src.glob("*.c"), "-o", exe)
    clean = t / "fresh"
    with clean.open("xb") as f:
        f.truncate(128 * 1024 * 1024)
    run("mkntfs", "-FQ", "-s", "512", "-c", "4096", clean)
    dirty = t / "dirty"
    shutil.copyfile(clean, dirty)
    dirty_flag(dirty)
    run(exe, dirty, "deny")
    hiber = t / "hiber"
    shutil.copyfile(clean, hiber)
    marker = t / "marker"
    marker.write_bytes(b"hibr" + bytes(4092))
    run("ntfscp", hiber, marker, "/hiberfil.sys")
    run(exe, hiber, "deny")
    print("PASS dirty and hibernated volumes refused without writes")
    run(exe, clean)
    run("ntfsfix", "-n", clean)
