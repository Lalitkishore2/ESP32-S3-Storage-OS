"""Exercise the read-only firmware parser using only newly created temporary images."""
import os
import gzip
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import uuid
import zlib

root = Path(__file__).resolve().parents[1]


def run(*args):
    subprocess.run(args, check=True)


def wrap(image, kind):
    # A small synthetic EFI partition precedes the NTFS data partition on GPT.
    start = 4096
    sectors = image.stat().st_size // 512
    end = start + sectors - 1
    header = bytearray(start * 512)
    header[510:512] = b"\x55\xaa"
    if kind == "gpt":
        header[450] = 0xee
        struct.pack_into("<II", header, 454, 1, end + 33)
        entries = memoryview(header)[1024:1024 + 128 * 128]
        for i, (guid, first, last) in enumerate([
            ("c12a7328-f81f-11d2-ba4b-00a0c93ec93b", 2048, start - 1),
            ("ebd0a0a2-b9e5-4433-87c0-68b6b72699c7", start, end),
        ]):
            struct.pack_into("<16s16sQQ", entries, i * 128, uuid.UUID(guid).bytes_le,
                             uuid.uuid4().bytes_le, first, last)
        struct.pack_into("<8sIIIIQQQQ16sQIII", header, 512, b"EFI PART", 65536, 92, 0, 0,
                         1, end + 33, 34, end, uuid.uuid4().bytes_le, 2, 128, 128, zlib.crc32(entries))
        struct.pack_into("<I", header, 528, zlib.crc32(header[512:604]))
    else:
        header[450] = 7
        struct.pack_into("<II", header, 454, start, sectors)
    output = image.with_suffix("." + kind)
    with output.open("xb") as dst, image.open("rb") as src:
        dst.write(header)
        shutil.copyfileobj(src, dst)
        dst.write(bytes(33 * 512))
    return output


with tempfile.TemporaryDirectory() as temp:
    d = Path(temp)
    check, small, large, image = (d / name for name in ("check", "small", "large", "test.img"))
    run(os.environ.get("CXX", "g++"), "-std=c++11", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-no-pie", "-I" + str(root / "include"),
        root / "src/ntfs_reader.cpp", root / "test/native/ntfs_test.cpp", "-o", check)
    small.write_bytes(b"hello\n")
    large.write_bytes(bytes(range(256)) * 512)
    with image.open("xb") as f:
        f.truncate(64 * 1024 * 1024)
    run("mkntfs", "-FQ", image)
    run("ntfscp", image, small, "/Hello.txt")
    run("ntfscp", image, large, "/Large.bin")
    run(check, image, large)
    for i in range(80):
        run("ntfscp", image, small, f"/entry{i}")
    run(check, wrap(image, "mbr"), large)
    gpt = wrap(image, "gpt")
    run(check, gpt, large)
    with gpt.open("r+b") as f:
        f.seek(1024 + 64)
        f.write(b"X")
    run(check, gpt, large, "reject")
    workspace = d / "HUBSTORE.IMG"
    workspace.write_bytes(gzip.decompress((root / "installer/workspace.gz").read_bytes()))
    run("ntfscp", image, workspace, "/HUBSTORE.IMG")
    image = image.rename(d / "prepared.img")
    drivers = root / "src/filesystems"
    writer = d / "writer"
    run("gcc", "-g", "-std=gnu11", "-fsanitize=address,undefined", "-no-pie",
        "-I", drivers / "ext", root / "test/native/volume_test.c",
        *drivers.glob("ext/*.c"), *drivers.glob("ex/*.c"), "-o", writer)
    for volume in (image, wrap(image, "mbr"), wrap(image, "gpt")):
        result = subprocess.check_output([check, volume, workspace, "workspace"], text=True)
        first, count = result.split()[-2:]
        before = volume.read_bytes()
        start = int(first) * 512
        end = start + int(count) * 512
        run(writer, "exfat", volume, first, count)
        after = volume.read_bytes()
        assert before[:start] == after[:start] and before[end:] == after[end:]
        assert before[start:end] != after[start:end]
        extracted = d / "payload.img"
        extracted.write_bytes(after[start:end])
        run("fsck.exfat", "-n", extracted)
        print("PASS NTFS workspace isolation", volume.name)
    run("ntfsfix", "-n", image)
    run("ntfscp", image, small, "/hiberfil.sys")
    run(check, image, workspace, "deny")
