"""Build and exercise the firmware storage code on a POSIX host with g++."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="storage-os-unit-") as temporary:
    executable = Path(temporary) / "storage_test"
    subprocess.run([
        os.environ.get("CXX", "g++"), "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie",
        '-DVFS_MOUNT_PATH="test_media"', "-Itest/native/stubs", "-Iinclude",
        "test/native/storage_test.cpp", "src/mm_manager.cpp", "src/mm_page_table.cpp",
        "src/mm_io.cpp", "src/storage_path.cpp", "src/storage_service.cpp", "src/ntfs_reader.cpp", "-Wl,--wrap=fsync", "-o", str(executable),
    ], cwd=root, check=True)
    subprocess.run([str(executable)], cwd=temporary, check=True,
                   env={**os.environ, "ASAN_OPTIONS": "detect_leaks=0"})
