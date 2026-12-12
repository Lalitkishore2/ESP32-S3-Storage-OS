"""Run file operations exclusively on new temporary regular files."""
from pathlib import Path
import tempfile
import subprocess as sp

root = Path(__file__).resolve().parents[1]
drivers = root / "src/filesystems"
with tempfile.TemporaryDirectory() as temp:
    binary = Path(temp) / "volume"
    sp.run(["gcc", "-g", "-std=gnu11", "-fsanitize=address,undefined", "-no-pie",
            "-I", drivers/"ext", root/"test/native/volume_test.c",
            *drivers.glob("ext/*.c"), *drivers.glob("ex/*.c"), "-o", binary], check=True)
    for fmt, options, check in [
        ("exfat", [], ["fsck.exfat", "-n"]),
        ("ext4", ["-q", "-O", "^has_journal,^metadata_csum_seed,^orphan_file"], ["e2fsck", "-fn"])
    ]:
        image = Path(temp) / (fmt+".img")
        with image.open("xb") as out:
            out.truncate(128*1024*1024)
        sp.run(["mkfs."+fmt, *options, image], check=True)
        sp.run([binary, fmt, image], check=True)
        sp.run([*check, image], check=True)
