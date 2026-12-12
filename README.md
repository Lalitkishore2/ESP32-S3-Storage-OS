# ESP32-S3 Storage Hub

Firmware for an ESP32-S3 N16R8 with one USB mass-storage drive. It provides an authenticated hotspot dashboard, binary file streaming, staged uploads, logical USB eject, PSRAM-backed pages, and optional signed OTA. A separate UART example demonstrates the storage SDK.

## Import a PlatformIO project

On Windows, run `.\Import-Project.ps1` from this checkout. Choose a trusted Arduino ESP32 project's `platformio.ini`. The helper builds a separate combined firmware and opens Explorer and the USB installer. Select the generated `.integrated.bin` under **Install → Integrated firmware**. See [source compatibility and terminal controls](docs/IMPORT.md).

## Choose a mode

| Mode | How to start | Access while running |
| --- | --- | --- |
| Storage | Normal boot or **Stop project** | File manager and cache. The project task sleeps. |
| Integrated | **Start integrated** or run a USB profile | Files stay online on port 80. Project telemetry runs on port 8080. |
| Standalone | Install a trusted slot 1 application over COM. Later use **Start standalone** with storage unplugged. | The application controls the board. Return through the application or COM. |

See [project development, USB profiles and recovery](docs/MODES.md).

[Project history, test coverage and next priorities](docs/EVOLUTION.md)

## Two drives on shared Wi-Fi

Use one native USB storage port per board. COM connects to the USB-to-serial bridge for programming and power. This firmware mounts one volume per board and does not support hubs. Use **Open another board** to open the storage.local chooser in a separate tab. Choose a different board ID and sign in there. If local name resolution is unavailable, open each board's IP address directly. Each board has independent permissions, eject controls and project state.

The drive panel lists MBR entries as hexadecimal type, starting sector and sector count. A small boot partition on a large stick can explain a capacity mismatch. The remaining space may belong to other partitions. Never repartition a drive without a verified backup.

## USB filesystem support

Use FAT32 for saving files. The dashboard identifies the mounted FAT variant, NTFS or exFAT, reports physical drive and mounted volume sizes separately, and shows current write access. Experimental NTFS and exFAT support allows browsing and downloading ordinary files. The dashboard labels both as read-only and disables changes. The firmware uses a sector reader without registering a writable filesystem for either format. It does not check Windows ACLs. Anyone with dashboard credentials can read accessible files, so use only media you intend to share.

- Requires USB mass storage with 512-byte logical sectors and a capacity below 2 TiB.
- The reader supports standalone NTFS or exFAT, the first matching MBR type 07 partition, or the first matching Microsoft Basic Data partition on a standard GPT with 128-byte entries. EFI partitions are skipped on GPT.
- Use exact filenames. The reader limits record and index sizes to 4 KiB and names to 255 UTF-8 bytes. It skips system files, reparse points, sparse, compressed and encrypted files, DOS aliases and names with surrogate pairs. Complex extents and large directory trees may fail. Existing listing and transfer limits apply. NTFS and exFAT free space is unknown.
- Experimental exFAT reads require a clean version 1.0 volume with one FAT and a valid main boot checksum. The reader handles contiguous and chained data, uses exact names and limits directory scans to 2 MiB. It skips system entries and unsupported names. Install exfatprogs to include a disposable formatted image in the native tests.
- BitLocker volumes, ext4 and APFS are unsupported. The reader does not repair filesystems or replay journals. Safely eject media from the computer before use.

Run `python3 scripts/test_ntfs.py` on Linux with g++, sanitizers and ntfs-3g utilities. It builds disposable file images in a temporary directory. No hardware disk is needed.

## Browser installation

[Open the USB installer](https://lalitkishore2.github.io/ESP32-S3-Storage-OS/)

1. Open the released `index.html` in desktop Chrome or Edge, either locally or on a trusted HTTPS site. The installer includes the flasher and firmware. Users do not need PlatformIO, Node or Python. Windows must recognize the USB serial bridge. See [Web Serial](https://developer.chrome.com/docs/capabilities/serial) and [esptool-js](https://github.com/espressif/esptool-js).
2. Remove external media, back up the board and connect its UART port using a USB data cable. Close serial monitors. Confirm N16R8 compatibility and the MAC address before installing. Installation rewrites the bootloader, partition table, OTA selection and app0. It leaves NVS in place. It does not securely wipe a used board.
3. Select **Set Wi-Fi and dashboard login during installation** before flashing, or use **Wi-Fi** afterwards. Choose a different login ID per board (1–20 lowercase letters, digits or internal hyphens) and a unique dashboard password. Enter each password twice. Blank Wi-Fi credentials mean an open network. Leaving both dashboard passwords empty explicitly enables anonymous read access.
4. On just one board select **Make this the main board**. Visit `http://storage.local/`, enter the target ID, then enter your password on that board. The selected ID is filled in automatically. Use **Sign out** when finished. For example, a secondary board named `office` uses `http://storage-office.local/`. The main board's own dashboard is at `http://storage.local/dashboard`. The chooser constructs the destination from the ID. It has no directory of passwords and cannot detect duplicate IDs. Check the destination before signing in.
5. Use **Find dashboard over USB** for the DHCP address if multicast is unavailable. Use the direct IP from the hotspot phone if peers cannot communicate. Older settings retain the MAC-based hostname and `admin` until reconfigured. Anyone with physical UART access can change the credentials. Settings persist in unencrypted NVS.

### Switch programs over COM

Safely eject and unplug drives first. Save a copy of the installer that flashed your board. **Programs** verifies the exact partition table and Storage OS image before changing boot selection. Launch the bundled USB Inspect or a trusted standalone ESP32-S3 application binary up to 4 MiB with an appended SHA-256. This resets OTA selection and replaces the slot 1 backup. Slot 0 retains Storage OS. Programs run with full device privileges and can modify either slot or settings.

In USB Inspect, hold BOOT for two seconds and release, or send `r` over UART at 115200 baud. Compatible apps can call `StorageHubApp::returnToStorage()`. Otherwise use **Programs → Return to Storage OS** in the matching installer. This rewrites boot selection only. A damaged slot 0 or partition layout needs a full reinstall. Storage OS requests 240 MHz and disables Wi-Fi sleep in station mode. The dashboard reports the actual clock.

Shared Wi-Fi starts with read-only file access. Signed-in operators can control projects and eject media. For backed-up FAT media only, choose **Programs → Enable writes** over COM in the installer or send `WRITE ON` at 115200 baud. Refresh the dashboard. Ejecting, changing drives, restarting or sending `WRITE OFF` revokes the permission. Guests, NTFS and exFAT stay read-only. The standalone hotspot retains FAT write support. Use a trusted network because HTTP is unencrypted.

To build the single-file site after building both profiles with `pio run -e esp32-s3-devkitc-1 -e usb-inspect`, run `npm ci --prefix installer` and `npm run build --prefix installer`. Distribute only `installer/dist/index.html`. For a local preview run `python -m http.server 8765 --bind 127.0.0.1 --directory installer/dist`.

For manual provisioning at 115200 baud send a line containing four tab-separated fields, `STA`, the SSID (1–32 bytes), the Wi-Fi passphrase (8–63 bytes or empty for open Wi-Fi), and a dashboard password (1–63 bytes). For anonymous read access use `PUBLIC` instead of `STA` and keep the last field empty, including the final tab. Tabs, CR, LF and NUL cannot appear inside fields. The board saves settings and restarts. Send `STATUS` for the address.

## Hardware

| Signal | ESP32-S3 N16R8 |
|---|---|
| USB D− | GPIO19 |
| USB D+ | GPIO20 |
| USB GND | Board GND and USB supply return |
| USB VBUS | Current-limited 5 V source sized for the drive |
| Programming and console | Separate USB-to-UART connection, 115200 baud |

On a two-port DevKitC-1, use the connector labelled **UART** to flash and provision. Native USB OTG uses the separate data path. Check your board revision before adding USB power. Measure VBUS to GND at the host connector and expect close to 5 V under load. Provide power isolation if using an external VBUS supply so it cannot backfeed a PC. Use a backed-up FAT32 drive with 512-byte logical sectors. The firmware mounts with automatic formatting disabled. [Espressif DevKitC-1 pinout and schematic](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/)

## Build and run on Windows

```powershell
$pio = "$HOME/.platformio/penv/Scripts/pio.exe"
$py = "$HOME/.platformio/penv/Scripts/python.exe"
& $pio run -e esp32-s3-devkitc-1 -e usb-inspect
& $py scripts/validate_build.py .pio/build/esp32-s3-devkitc-1 .pio/build/usb-inspect
& $pio device list
```

The build pins PlatformIO Espressif32 7.0.1, Arduino-ESP32 2.0.17, and usb-host-msc 1.1.4. Validation used PlatformIO Core 6.2.0. The board config uses QIO flash and OPI PSRAM.

1. If the board already has the old 8 MiB layout, follow [backup and migration](docs/MIGRATION.md) before uploading.
2. Connect the board over UART. Run `& $pio run -e esp32-s3-devkitc-1 -t upload`. Append `--upload-port COMx` to select a specific port.
3. Open the UART at 115200 with local echo disabled and Enter sending LF or CRLF. Tap RESET to see the provisioning prompt. On first boot send two distinct 16–63 character passwords, separated by one space. The first is the hotspot password, the second is the admin password. Use printable characters other than whitespace and choose unique values per device. Firmware stores them in NVS.
4. Join the `hub-xxxxxxxxxxxx` hotspot named on UART and open `http://192.168.4.1/`. Sign in as `admin`.
5. Use **Eject USB** before removing the drive. The release response indicates the software has closed and unmounted the drive. Persistence through power loss depends on the drive.

The dashboard reports heap, PSRAM heap, USB free space, cache counts, reset reason, uptime and firmware slot. It supports binary upload/download, mkdir, move, delete and eject. Uploads are capped at 64 MiB and cannot overwrite existing files. Move also rejects existing destinations. Directory lists show up to 256 entries. Recursive deletion has a depth and entry budget and can partially complete.

| Method and route | Input |
|---|---|
| GET `/api/stats` | System and mount telemetry |
| GET `/api/list`, `/api/download` | `path` |
| PUT `/api/upload` | `path` and raw binary body |
| POST `/api/mkdir`, `/api/delete` | `path` and empty body |
| POST `/api/move` | `path`, `destination` and empty body |
| POST `/api/eject` | Empty body |

Paths are URL-encoded query values relative to the USB root. Requests must fit the framework's 512-byte URI buffer. Use HTTP Basic with the hotspot admin credentials. Changes also require `X-Storage-Request: 1`. [Security and signed OTA](SECURITY.md)

## Flash layout v1

| Region | Start | Size |
|---|---:|---:|
| Bootloader area | 0x000000 | 32 KiB |
| Partition table | 0x008000 | 4 KiB |
| NVS | 0x009000 | 20 KiB |
| OTA metadata | 0x00E000 | 8 KiB |
| App 0 | 0x010000 | 4 MiB |
| App 1 | 0x410000 | 4 MiB |
| Internal filesystem reserve | 0x810000 | 7.875 MiB |
| Core-dump reserve | 0xFF0000 | 64 KiB |

The exclusive end address is `0x1000000`. PlatformIO's size summary reports the 4 MiB application slot limit. The ROM UART mode provides recovery. Internal filesystem mounting and core-dump collection are future work. [Espressif partition documentation](https://docs.espressif.com/projects/esp-idf/en/v4.4.7/esp32s3/api-guides/partition-tables.html)

## SDK and verification

Build `usb-inspect` to run the standalone example. Put `inspect.bin` in the drive root. The firmware reads up to 16 bytes on each mount and accepts `e` on UART to request eject. The SDK uses `StorageHubApp::begin()` and `poll()` with the shared `StorageReader` and `StagedStorageFile` APIs. Use `mm_read()` and `mm_write()` for explicitly named 4 KiB pages.

```powershell
wsl.exe --exec python3 scripts/test_native.py
& $py scripts/check_dashboard.py
& $py scripts/check_credentials.py
& $py scripts/hardware_smoke.py --samples 5 --mib 1
```

The last command requires a provisioned board and a backed-up FAT32 drive. USB Full Speed has a raw line rate of 12 Mbps. The benchmark reports actual HTTP transfer measurements when run on hardware. [Espressif USB host performance notes](https://docs.espressif.com/projects/esp-iot-solution/en/latest/esp-iot-solution-en-master.pdf)

See [Architecture](docs/ARCHITECTURE.md), [Audit and limitations](docs/AUDIT.md), [Build results](docs/VALIDATION.md), [Hardware tests](docs/HARDWARE_TESTS.md) and [Changelog](CHANGELOG.md). The repository currently has no top-level license. Dependencies retain their own licenses.
