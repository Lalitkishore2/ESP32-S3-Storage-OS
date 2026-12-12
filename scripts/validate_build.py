"""Check the generated N16R8 partitions and application image."""
import argparse
import csv
import hashlib
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[1]
FLASH_SIZE = 0x1000000
TYPES = {"app": 0, "data": 1}
SUBTYPES = {"ota_0": 0x10, "ota_1": 0x11, "ota": 0, "nvs": 2, "coredump": 3, "spiffs": 0x82}
ENTRY = struct.Struct("<HBBII16sI")


def check(condition, message):
    if not condition:
        raise SystemExit(message)


def validate_image(image, label):
    check(len(image) >= 24 and image[0] == 0xE9, f"Invalid {label} header")
    check(int.from_bytes(image[12:14], "little") == 9, f"{label} does not target ESP32-S3")
    check(1 <= image[1] <= 16, f"Invalid {label} segment count")
    offset = 24
    checksum = 0xEF
    for _ in range(image[1]):
        check(offset + 8 <= len(image), f"Truncated {label} segment header")
        _, size = struct.unpack_from("<II", image, offset)
        offset += 8
        check(offset + size <= len(image), f"Truncated {label} segment")
        for byte in memoryview(image)[offset:offset + size]:
            checksum ^= byte
        offset += size
    checksum_offset = offset | 15
    check(checksum_offset < len(image) and image[checksum_offset] == checksum,
          f"Invalid {label} image checksum")
    end = checksum_offset + 1
    check(image[23] == 1 and len(image) == end + 32, f"Missing or malformed {label} SHA-256 trailer")
    check(hashlib.sha256(image[:end]).digest() == image[end:], f"Invalid {label} SHA-256 trailer")


def validate(build):
    with (ROOT / "partitions/n16r8-v1.csv").open(newline="") as stream:
        table = {
            row[0].strip(): (TYPES[row[1].strip()], SUBTYPES[row[2].strip()],
                             int(row[3], 0), int(row[4], 0))
            for row in csv.reader(line for line in stream if not line.startswith("#"))
            if row
        }
    binary = (build / "partitions.bin").read_bytes()
    entries = {}
    end = 0x9000
    for start in range(0, len(binary), ENTRY.size):
        magic, kind, subtype, offset, size, name, flags = ENTRY.unpack_from(binary, start)
        if magic == 0xEBEB:
            check(binary[start + 16:start + 32] == hashlib.md5(binary[:start]).digest(),
                  "Partition table MD5 mismatch")
            check(all(byte == 0xFF for byte in binary[start + 32:]), "Unexpected partition footer")
            break
        check(magic == 0x50AA and not flags, f"Unexpected partition entry at {start:#x}")
        label = name.rstrip(b"\0").decode("ascii")
        check(label not in entries, f"Duplicate partition {label}")
        check(size > 0 and size % 0x1000 == 0 and offset % (0x10000 if kind == 0 else 0x1000) == 0,
              f"Invalid alignment for {label}")
        check(offset >= end and offset + size <= FLASH_SIZE, f"Invalid bounds for {label}")
        end = offset + size
        entries[label] = (kind, subtype, offset, size)
    else:
        raise SystemExit("Missing partition table checksum")
    check(entries == table and end == FLASH_SIZE, "Generated table differs from the 16 MiB CSV")
    check(entries["otadata"] == (1, 0, 0xE000, 0x2000), "Incorrect OTA metadata partition")
    check(entries["app0"][2] == 0x10000, "Incorrect serial upload destination")

    image = (build / "firmware.bin").read_bytes()
    validate_image(image, "application")
    check(image[3] >> 4 == 4, "Image flash size header differs from 16 MiB")
    check(len(image) <= min(entries["app0"][3], entries["app1"][3]), "Application exceeds an OTA slot")
    boot = (build / "bootloader.bin").read_bytes()
    check(len(boot) <= 0x8000, "Bootloader overlaps the partition table")
    validate_image(boot, "bootloader")
    print(f"PASS {build.name}: 16 MiB, {len(entries)} partitions, {len(image):,} bytes app")
    for name in ("bootloader.bin", "partitions.bin", "firmware.bin"):
        print(f"{hashlib.sha256((build / name).read_bytes()).hexdigest()}  {name}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", nargs="+", type=Path)
    for directory in parser.parse_args().build:
        validate(directory)
