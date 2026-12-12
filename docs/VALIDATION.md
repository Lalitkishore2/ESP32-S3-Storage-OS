# Validation results

## 12 December 2026 · Direct NTFS on the 32 GB USB stick

The local SerialEcho build on COM6 and COM7 used a Windows-formatted NTFS 3.1 partition with 512-byte sectors and 4096-byte clusters. The first mount refused writes because the NTFS journal indicated an unclean shutdown. After Windows checked, flushed and dismounted the volume, both boards enabled native writes. No workspace image was present.

Each dashboard created a directory, uploaded a binary, renamed it, switched to read-only, downloaded it for comparison and removed the temporary entries while the integrated serial echo was running. Each board then saved a separate 65,539-byte file in the root. COM7 verified COM6's file. Windows read both files with matching SHA-256 hashes and the original Windows marker files remained intact.

| File | SHA-256 |
| --- | --- |
| FROM6.BIN | `4f0400086c74434dfe6fb92bb7858149f5bd2e02e7915a74d03cbc391b0f0e2e` |
| FROM7.BIN | `30c26970b52be2e2944bb36c249b5b06ec0a704013673df71cb863567d3c1d54` |

This test covers one data stick and clean removal. It does not establish power-loss safety, hard disk compatibility or support for other NTFS layouts.

## 12 December 2026 · Dashboard and installer

The browser tests include switching between the V1 and light themes and between list and tile views at 320 pixels. Selection survives layout changes, and the browser remembers both preferences across reloads.

The desktop and mobile layouts cover the installer, Wi-Fi, programs, board selection, login, disconnected storage, read-only and writable files, and the live viewer. The local browser fixture uses sample drive data. Checks at 320, 390, 768, 1024 and 1280 CSS pixels found no horizontal page overflow or JavaScript exceptions.

The dashboard regression suite exercises credential rejection, guest restrictions, session expiration, failed listings after a drive swap, stale write requests, hot-plug updates, long filenames and file operations with an integrated terminal. A delayed background status response must allow foreground project controls and subsequent drive updates. The installer suite uses a simulated serial port to test credential confirmation, explicit public access, masking, write commands and workspace selection.

To repeat after building the installer, use Node.js and Microsoft Edge on Windows. The tests never open a physical serial port. To use a different Chromium executable, set `BROWSER_PATH` to its absolute path.

```powershell
npm install --prefix .cache/browser --no-save playwright-core@1.66.0
$env:NODE_PATH = (Resolve-Path '.cache/browser/node_modules').Path
node --test scripts/test_dashboard_browser.cjs
node scripts/test_installer_browser.cjs
```

These checks cover simulated browser workflows. They cannot establish Wi-Fi latency, USB power stability, physical media integrity or real-device endurance.

## 12 December 2026 · NTFS workspace

Desktop tests compared the entire area outside the exFAT payload before and after writes in whole-volume, MBR and GPT fixtures. All comparisons matched. The payload passed `fsck.exfat -n` and the whole NTFS image passed `ntfsfix -n`. The ESP32-S3 passed workspace creation of a test folder, write, sync, rename, remount, read-back and removal in a 32 MiB NTFS fixture using a PSRAM write cache. A separate file remained readable.

A larger USB-backed NTFS fixture failed on the previously intermittent 32 GB FAT32 stick. A subsequent mount could not read the partition, so writes stopped. The diagnostic now uses RAM for this test. This is **not** physical NTFS stick verification. No hard disks were tested.

## 12 December 2026 · COM6 USB filesystem tests

The 32 GB USB stick (090c:1000, 512-byte sectors) kept its FAT32 partition throughout. [Repeat the tests](HARDWARE_TESTS.md#test-multiple-filesystems-on-one-fat32-stick).

| Filesystem | Test medium | Result |
| --- | --- | --- |
| FAT32 | Physical stick, authenticated dashboard and API | Passed upload and byte comparison for 0, 1, 511, 512, 513, 16383, 16384, 16385 and 1048579 bytes. A separate 1 MiB round trip passed conflict rejection, rename, list and delete. Disabled writes and stale generations were rejected. |
| FAT12 and FAT16 | Separate 4 MiB files on the stick | Both passed ESP-IDF FatFs create, write, sync, rename, remount, 16 KiB comparison and removal. |
| exFAT and journal-free ext4 | Separate 4 MiB files on the stick | Both blocked read-only creation and passed write, sync, rename, remount, 16 KiB comparison and removal. Independent desktop images also passed fsck.exfat and e2fsck. |
| NTFS | 4 MiB file on the stick | The ESP32 mounted the image and read the expected ten bytes from hello.txt. The driver has no write interface. |

The diagnostic deleted its temporary files and ejected the stick. The original SerialEcho app0 image was restored with flash hash verification. No hard disks were involved. These results do not establish compatibility with every physical partition layout or every filesystem feature.

## 12 December 2026 · Three-mode verification

Test hardware comprised two ESP32-S3 N16R8 boards on shared Wi-Fi. Both used the imported SerialEcho build in slot 0 and the already approved USB Inspect example in slot 1. The current USB Inspect source was also compiled and image-validated separately.

| Check | Result |
| --- | --- |
| Storage | Both returned to app0 at 240 MHz. Each reported 16 MiB flash and 8 MiB PSRAM. Both previously mounted the same 32 GB FAT32 stick after the USB command fix. |
| Integrated | Both started SerialEcho, echoed unique terminal lines, showed the port 8080 view, resumed after reset and stopped without rebooting. On one board the project tick counter advanced during a FAT32 directory read. File writes stayed disabled during this pass. |
| Standalone | Both rejected an incorrect digest, launched their approved USB Inspect image, remained in that app across reset and returned to slot 0 on the UART return command. |
| Transition guards | A mounted drive blocked standalone selection. An active integrated project also blocked it. Duplicate project start was rejected. |
| Browser | Desktop and phone-sized Edge sessions passed board selection, bad-password rejection, sign-in, reload, other-board navigation and sign-out. The test waits for the Start button to enable after refresh. |
| Offline | Native storage and USB startup tests, simulated installer, dashboard route checks, import tests, both firmware builds and corruption rejection passed. Disposable exFAT and ext4 images passed read/write, remount and filesystem checks. NTFS image tests passed. |

| Current profile | Application binary | Static RAM reported by PlatformIO |
| --- | ---: | ---: |
| Standard Storage OS | 998,064 B | 100,488 B |
| USB Inspect | 434,560 B | 71,344 B |

Hardware limits remain. The test stick had previously disconnected during laptop reads. Its mount test does not establish media integrity. Two bus-powered hard disks failed before filesystem detection on an earlier build. Both made abnormal sounds and were disconnected. The latest USB changes have not been verified on those disks. Physical exFAT and ext4 writes, power-loss resilience and thermal endurance remain unverified.

## Historical rebuild measurements

The figures and notes below describe an earlier build.

| Firmware | PlatformIO flash usage | Static RAM | Binary size |
|---|---:|---:|---:|
| Baseline on the previous workspace, 8 MiB layout | 981,637 B | 94,428 B | — |
| Updated Storage Hub, N16R8 | 827,881 B | 64,396 B | 828,240 B |
| Standalone usb-inspect, N16R8 | 355,913 B | 39,504 B | 356,272 B |

The primary build reports 153,756 fewer bytes of flash usage and 30,032 fewer bytes of static RAM. The new profile changed the feature set as documented in the changelog. These are link-time measurements. Runtime heap, CPU and throughput were not measured.

- Both firmware profiles built successfully on Windows using PlatformIO Core 6.2.0 and Espressif32 7.0.1.
- An independent build with a temporary ECDSA P-256 public key compiled and linked the optional OTA path, and the generated image contained that public key. The test key was used for build verification only.
- The binary validation script checked all six partitions against the CSV, ESP-IDF partition checksum, boundaries, ESP32-S3 image headers and the 4 MiB slot limit for both profiles.
- Native storage tests passed under WSL with GCC, AddressSanitizer and UndefinedBehaviorSanitizer. They cover path restrictions, hash-chain deletion, duplicate and invalid page IDs, pinning in the table, failed sync and eviction, media generation, page corruption and short records, and staged binary file operations.
- Cppcheck 2.11 passed its warning, performance and portability checks for the active firmware source. Node accepted the embedded JavaScript and route validation. The targeted tracked-source check found no hardcoded Wi-Fi credential patterns.
- On 22 November 2026, the ESP32-S3 N16R8 was tested over CH343 UART on COM6. The flash backup read all 16,777,216 bytes before upload. Esptool verified all programmed ranges. UART confirmed 16,777,216 bytes of flash and 8,388,608 bytes of PSRAM. Invalid initial provisioning was rejected, valid provisioning started the hotspot, and credentials persisted across reboot.

| Default firmware artifact | SHA-256 |
|---|---|
| Storage Hub firmware | `5852869f274ef7ca3d18724c12095e6d7be536766179ca0d7280e84681cb13c5` |
| Standalone firmware | `ad0271ac0223bd5155b28cc6edcb1c5f0e6adb644894da6b94211161e310aba5` |
| Partition table for both | `df213a5db8bdf71f4744df0d33a2a61d481314d9aa5ec2b13835d5f3e0c10240` |

## Hardware evidence

- The 32 GB FAT test volume reported 32,194,412,544 bytes of capacity. Dashboard and authenticated stats returned HTTP 200, unauthenticated stats returned 401, and eject without the write header returned 403.
- Three 1 MiB file round trips completed with matching bytes and SHA-256 hashes, a verified duplicate rejection, rename, list and deletion. The short run measured 0.351 MiB/s upload and 0.236 MiB/s download. Logical eject returned HTTP 200 and status then showed unmounted.
- The first duplicate upload exposed a Windows TCP reset instead of the HTTP conflict response. The fix drains small rejected uploads before closing. A subsequent test run lost its network connection before completion. Endurance and transfer-loss behavior still need testing.
- Signed OTA rejected an invalid signature, staged a valid image without changing the running slot, and activated it. The initial rollback test found that Arduino defaulted to early confirmation. The firmware now overrides that hook. With the fix, the standalone test image booted, read the expected 16 bytes from USB, and rolled back to app0 on reset without confirming the slot.
- A signed Storage Hub image subsequently booted app1 and reported committed after the health check. That exact image passed three more 1 MiB round trips at 0.352 MiB/s upload and 0.236 MiB/s download, followed by successful eject. The standard image was then restored by UART. It booted app0 with OTA disabled and reported USB waiting and zero capacity while the drive was unplugged.

See [Hardware validation](HARDWARE_TESTS.md) for remaining disconnect, power-loss, unsupported-media, near-full and endurance tests.

After the no-drive boot, the same FAT32 drive mounted without a reset at 587 seconds of uptime. Three additional 1 MiB file round trips passed at 0.321 MiB/s upload and 0.228 MiB/s download. The Windows Wi-Fi connection dropped during an attempted longer read before any USB removal. No active USB-disconnect result was recorded.

A separate COM6-only test used the same storage implementation in the standalone firmware. Physically removing the drive stopped an in-flight read after 9,216,000 cumulative verified bytes. UART reported the volume unmounted. Reinsertion advanced the media generation from 1 to 2 while uptime continued. The board read back and compared all 524,288 fixture bytes and removed that fixture. The PC stayed on its normal Wi-Fi. Interrupted writes and power-loss behavior remain unverified.
