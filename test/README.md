# Testing Storage OS

Run commands from the repository root. The host tests use local fixtures and disk images. They require no connected ESP32 or USB drive.

## Storage regression tests

Use Linux or Ubuntu in WSL with Python 3. Install the compiler and filesystem utilities once.

```sh
sudo apt-get update
sudo apt-get install -y build-essential ntfs-3g exfatprogs e2fsprogs dosfstools
```

Run the suites individually to isolate failures.

```sh
python3 scripts/test_native.py
python3 scripts/test_volumes.py
python3 scripts/test_ntfs.py
python3 scripts/test_direct_ntfs.py
```

From Windows PowerShell, prefix a command with `wsl.exe --exec`, for example `wsl.exe --exec python3 scripts/test_native.py`.

The [native harness](native/) uses firmware code for the page table, cache, page file, paths and file streams with host substitutes for hardware. The volume and NTFS tests exercise filesystem images. A passing image test alone cannot verify USB power, removal or persistence across devices.

## Dashboard and project checks

With Python and Node.js available, run the following checks.

```sh
python3 scripts/check_credentials.py
python3 scripts/check_dashboard.py
python3 scripts/test_import.py
```

Use [SerialEcho](platformio/SerialEcho/) with the [import guide](../docs/IMPORT.md) to check the live terminal. See [validation](../docs/VALIDATION.md) for browser checks and [hardware tests](../docs/HARDWARE_TESTS.md) for board tests and HTTP benchmarks.

The [CI workflow](../.github/workflows/firmware.yml) includes the build and firmware image checks.
