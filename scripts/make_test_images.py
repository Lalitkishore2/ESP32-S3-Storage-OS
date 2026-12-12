"""Generate sparse, known test fixtures. No physical disk paths are accepted."""
from pathlib import Path
import gzip
from subprocess import run
from tempfile import TemporaryDirectory

output = Path(__file__).resolve().parents[1] / ".cache" / "fixtures.h"
output.parent.mkdir(exist_ok=True)
with TemporaryDirectory() as tmp, output.open("w") as header:
    marker = Path(tmp) / "marker"
    marker.write_bytes(b"Storage OS")
    for kind, command in [
        ("fat12", ["mkfs.fat", "-F", "12", "-s", "4"]),
        ("fat16", ["mkfs.fat", "-F", "16", "-s", "1"]),
        ("exfat", ["mkfs.exfat", "-b", "32K"]),
        ("ext4", ["mkfs.ext4", "-q", "-O", "^has_journal,^metadata_csum_seed,^orphan_file"]),
        ("ntfs", ["mkntfs", "-FQ"]),
    ]:
        image = Path(tmp) / kind
        with image.open("xb") as f:
            f.truncate((32 if kind == "ntfs" else 4) * 1024 * 1024)
        run([*command, image], check=True)
        if kind == "ntfs":
            run(["ntfscp", image, marker, "/hello.txt"], check=True)
            workspace = Path(tmp) / "HUBSTORE.IMG"
            workspace.write_bytes(gzip.decompress((output.parent.parent / "installer/workspace.gz").read_bytes()))
            run(["ntfscp", image, workspace, "/HUBSTORE.IMG"], check=True)
        print(f"static const Sector {kind}_image[] = {{", file=header)
        with image.open("rb") as f:
            for index in range(image.stat().st_size // 512):
                data = f.read(512)
                if len(data) != 512:
                    raise ValueError("Short fixture")
                if any(data):
                    print("{", index, ",{", ",".join(map(str, data.rstrip(b"\0"))), "}},", file=header)
        print("};", file=header)
