"""Create a new, fully initialized exFAT payload for a Storage OS NTFS workspace."""
import gzip
from pathlib import Path
import subprocess
import tempfile


def create(target):
    with tempfile.TemporaryDirectory() as temp:
        payload = Path(temp) / "payload.img"
        with payload.open("xb") as f:
            f.truncate(8 * 1024 * 1024)
        subprocess.run(["mkfs.exfat", "-b", "32K", "-L", "HUBSTORE", payload], check=True)
        with target.open("xb") as f:
            f.write(b"StorageOS.begin.v1".ljust(4096, b"\0"))
            f.write(payload.read_bytes())
            f.write(b"StorageOS.end.v1".ljust(4096, b"\0"))


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temp:
        image = Path(temp) / "HUBSTORE.IMG"
        create(image)
        out = Path(__file__).resolve().parents[1] / "installer" / "workspace.gz"
        out.write_bytes(gzip.compress(image.read_bytes(), mtime=0))
