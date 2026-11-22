# ESP32-S3 Storage Hub

Firmware for an ESP32-S3 N16R8 with one USB mass-storage drive. It provides an authenticated hotspot dashboard, binary file streaming, staged uploads, logical USB eject, PSRAM-backed pages, and optional signed OTA. A separate UART example demonstrates the storage SDK.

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
4. Join the `Storage-xxxxxx` hotspot named on UART and open `http://192.168.4.1/`. Sign in as `admin`.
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
