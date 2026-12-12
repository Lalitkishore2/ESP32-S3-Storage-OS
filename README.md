# ESP32-S3 Storage OS

Share a USB drive over local Wi-Fi and run an Arduino project on the same ESP32-S3. Use the browser dashboard to manage files, view storage details and interact with the running project.

**[Open the USB installer](https://lalitkishore2.github.io/ESP32-S3-Storage-OS/)** · [Import a PlatformIO project](docs/IMPORT.md) · [Build from source](docs/BUILD.md) · [Documentation](docs/README.md)

[![Firmware and storage tests](https://github.com/Lalitkishore2/ESP32-S3-Storage-OS/actions/workflows/firmware.yml/badge.svg?branch=main)](https://github.com/Lalitkishore2/ESP32-S3-Storage-OS/actions/workflows/firmware.yml)

## Connect the board

Use an **ESP32-S3 N16R8** with 16 MiB flash, 8 MiB octal PSRAM and separate USB and serial connectors. Follow the printed labels. Port positions vary by board.

| Connector | Connect to | Purpose |
| --- | --- | --- |
| **COM / UART** | Computer with a USB data cable | Installation, provisioning, power and serial recovery |
| **USB / OTG** | One USB mass-storage device through a host adapter | Drive access through GPIO19 and GPIO20 |

Start with a backed-up FAT32 stick. Leave it unplugged during installation. For spinning disks, use independently powered storage. If a drive clicks, beeps or repeatedly stops spinning, disconnect it. [Drive compatibility and power](docs/STORAGE.md)

## Install and sign in

1. **Back up the board.** Installation replaces the bootloader, partition table, boot selection and slot 0 firmware. Saved settings can survive installation. For older layouts, read [migration and recovery](docs/MIGRATION.md) first.
2. **Connect COM** and close any serial monitor. Open the [installer](https://lalitkishore2.github.io/ESP32-S3-Storage-OS/) in desktop Chrome or Edge. If the port is missing, check the data cable and USB serial driver.
3. **Configure Wi-Fi.** Select **Set Wi-Fi and dashboard login during installation**. Enter a 2.4 GHz network, a unique board ID such as `office`, and a unique dashboard password. Confirm the passwords. Select **Make this the main board** on only one board per network.
4. **Choose USB port & install.** Leave **Integrated firmware** empty for the standard build. Verify the board identity in the overwrite prompt. Wait for flash verification and the board's IP address.
5. **Open the dashboard** from a device on the same network. Use the IP address shown by the installer or the addresses below. If you missed the address, use **Wi-Fi → Find dashboard over USB** with storage unplugged.
6. **Connect the drive** to native USB. Check the format, mounted capacity and access level. Try downloading a file. Use **Eject USB** and wait for confirmation before unplugging.

> **Privacy** — Public read-only access requires an explicit choice and empty dashboard password fields. Anyone on the network can then browse and download files. HTTP traffic is unencrypted. Use a trusted local network and keep the dashboard off the public internet. [Security and signed OTA](SECURITY.md)

## Find your board

| Destination | Address |
| --- | --- |
| Board chooser | [storage.local](http://storage.local/) |
| Main board directly | [storage.local/dashboard](http://storage.local/dashboard) |
| Secondary board with ID `office` | [storage-office.local](http://storage-office.local/) |
| Without local name resolution | `http://<board-IP>/dashboard` |

The chooser routes the ID to the selected board. Sign in there. Each board has its own session and drive. Use **Open another board** for a second tab. If your hotspot isolates clients, try the hotspot phone's browser or a network that allows devices to communicate.

## Manage files

FAT32 is the simplest choice for a first test. Compatible NTFS sticks also support ordinary files directly in Windows and Storage OS. You do not need `HUBSTORE.IMG` for direct access.

1. Mount a backed-up drive, sign in on a trusted network and check its capacity and format.
2. Choose **Enable writes** and confirm. All authenticated users of this board can now change files on this mount. Guests cannot enable writes.
3. Use **New folder**, **Upload**, **Move** (including rename), **Delete** and **Download**. File links also work in read-only mode.
4. Choose **Make read-only** to keep browsing without writes. To unplug, finish transfers, choose **Eject USB** and wait for confirmation.

Both network modes start with dashboard writes disabled. The installer and UART commands `WRITE ON` and `WRITE OFF` remain available.

| Filesystem | Access in this source tree |
| --- | --- |
| FAT12 / FAT16 / FAT32 | Browse, download and optional writes |
| exFAT | Experimental read/write on compatible volumes, with a read-only fallback |
| ext4 | Experimental reads on selected layouts. Writes require a compatible clean, journal-free volume |
| NTFS | Read ordinary files and enable [experimental direct writes](docs/STORAGE.md#direct-ntfs-writes) on clean NTFS 3.1 data sticks with 4 KiB clusters. The [workspace](docs/STORAGE.md#ntfs-workspace) is optional. |

The dashboard opens in the original charcoal and coral theme. Use **Light theme** to switch colors and **Tile view** to browse files as cards. Both settings stay in the browser for that board address. Select files to reveal batch actions.

The firmware mounts one volume per board and never formats a drive automatically. A 32 GB stick can expose a much smaller boot partition. Compare **Physical device** and **Mounted volume** before enabling writes. Uploads are limited to 64 MiB, and directory listings show up to 256 entries. [Full limits and protected enclosures](docs/STORAGE.md)

## Choose how to run your project

| Mode | What runs | What stays available |
| --- | --- | --- |
| **Storage** | Storage OS in slot 0 | File manager, drive details and system telemetry |
| **Integrated** | Storage OS plus one compiled project on core 1 | File manager on port 80, dashboard console and live view on port 8080 |
| **Standalone** | A separate firmware image in slot 1 | Only the services that app starts. Return to slot 0 for the Storage OS dashboard |

Choose **Integrated** if you want to use files while your project runs. The standard build includes a GPIO monitor. An imported build replaces the monitor with your sketch.

## Run a project

**Integrated** — Select **Start integrated**, then open **Live console & setup**. Use **Read in project** beside a file to send a sample read to the worker. **Stop project** returns to Storage mode without rebooting.

To build the included serial echo example on Windows, install PlatformIO and run this from the repository root.

```powershell
.\Import-Project.ps1 -Project ".\test\platformio\SerialEcho"
```

Install the generated `.integrated.bin` using **Install → Integrated firmware**. Start the project and send `hello`. The console should show `Received: hello`. The importer builds a temporary copy and leaves the original project unchanged. [Compatibility and limitations](docs/IMPORT.md)

**Standalone** — Stop the project, eject and unplug storage, then open **Programs** in the matching installer. Choose the bundled **USB Inspect** example or a trusted ESP32-S3 app. Installing replaces slot 1, including any OTA backup. Keep the matching installer and integrated image for recovery.

In USB Inspect, send `r` over UART or hold **BOOT** for two seconds and release. For an app without a return action, use **Programs → Return to Storage OS**. [Switching modes and recovery](docs/MODES.md)

## Documentation

| I want to… | Guide |
| --- | --- |
| Choose a drive or troubleshoot power | [USB storage](docs/STORAGE.md) |
| Use an existing sketch | [PlatformIO import](docs/IMPORT.md) · [Operating modes](docs/MODES.md) |
| Recover a board or upgrade an older layout | [Migration and recovery](docs/MIGRATION.md) |
| Build, test or use the HTTP API | [Build instructions](docs/BUILD.md) · [Test suite](test/README.md) |
| Check what works | [Validation results](docs/VALIDATION.md) · [Feature status](docs/EVOLUTION.md) · [Changelog](CHANGELOG.md) |

See the [documentation index](docs/README.md) for project structure, security, licensing and engineering notes.
