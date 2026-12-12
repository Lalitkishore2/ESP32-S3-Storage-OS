# Hardware validation

See [the hardware results](VALIDATION.md#hardware-evidence) for completed bench tests. Use a USB-to-UART link, a board whose module is marked N16R8, a multimeter, and at least two backed-up test drives. Keep UART logs for each test and record board revision, power source, USB drive model and firmware/partition SHA-256.

| Test | Procedure and expected result |
|---|---|
| Flash and PSRAM | Boot without a drive. UART should report physical 16,777,216-byte flash and 8,388,608-byte PSRAM. Check dashboard heap telemetry after provisioning. |
| First boot and provisioning | With fresh NVS, confirm no hotspot appears before valid provisioning. Repeat after reboot. Try one invalid password entry and confirm the device stays in provisioning. |
| USB power and mount | Check 5 V VBUS under load. Try boot with media, late insertion, repeated unplug/replug, then a second drive. Dashboard and UART should show transitions and fresh capacity. |
| Unsupported volume | Try a backed-up unsupported filesystem and a drive with a non-512-byte logical sector size if available. Check for mount failure and unchanged media. |
| File API | With FAT32 mounted, run the smoke test below. Confirm binary data returns byte-for-byte and existing files are preserved when an upload conflicts. |
| Eject and unplug | Eject and confirm the dashboard shows unmounted before removing. Repeat during a long request and verify it finishes or fails safely before teardown. On a disposable drive interrupt an upload by unplugging, reinsert, and inspect directory state and possible STGHUB temporary files. |
| Capacity and errors | Run with an almost-full disposable volume. Ensure a partial upload does not create the requested final filename. Check that the reported file and USB totals reflect the active volume. |
| Power interruption | On a disposable, backed-up FAT32 volume, interrupt transfer and page writes at several stages. Compare surviving records and run a filesystem check from a PC. Measure losses, including metadata failures. |
| Signed OTA | Using a trusted-key build, test missing/wrong signatures and an incomplete transfer. Verify the running slot never changes. Stage a valid signed build, verify the old slot remains active until activation, then check the new slot commits on boot. |
| Rollback and ROM recovery | Keep a known-good UART bundle. Test a signed test build that intentionally fails boot health checks, confirm the previous slot boots, then validate BOOT/RESET ROM recovery separately. |
| Standalone SDK | Flash the usb-inspect profile, insert a drive with inspect.bin and compare the printed 16 bytes. Send e and verify eject. |
| Endurance | Run the smoke benchmark for 1, 24 and 72 hours. Record memory at start/end, unexpected reset reason, round trips and errors. Repeat hot-plug/reboot between runs and record observed timings. |

From PowerShell with the default hotspot connected:

```powershell
$py = "$HOME/.platformio/penv/Scripts/python.exe"
& $py scripts/hardware_smoke.py --samples 10 --mib 1
& $py scripts/hardware_smoke.py --samples 5 --mib 8 --hours 1
```

Each run creates a random test directory and removes its files on success. The script prompts for the dashboard password. It reports round-trip byte verification, latency and throughput over Wi-Fi and USB combined. Use the 24- and 72-hour durations only on a disposable endurance drive.

On a trusted shared network, check the board and test stick in the dashboard. Send `WRITE ON` over UART, then run the following with your own board IP, login and USB ID. Send `WRITE OFF` after the test, including on failure.

```powershell
& $py scripts/hardware_smoke.py --host 192.168.1.50 --user lab --usb-id 090c:1000 --format FAT32 --samples 1
```

## Test multiple filesystems on one FAT32 stick

The separate `usb-images` application runs without Wi-Fi. It writes one new 4 MiB file at a time on a backed-up FAT32 stick. The ESP32 runs the filesystem drivers against those files. The test cannot validate physical partition selection, power loss or hard disk startup.

1. Record the USB ID and exact device byte count from the dashboard stats. Eject the stick. Keep a copy of the current app0 firmware and confirm the board boots app0 with the N16R8 layout before proceeding.
2. In Linux or WSL with dosfstools, exfatprogs, e2fsprogs and ntfs-3g installed, run `python3 scripts/make_test_images.py` in the repository. The generator formats temporary regular files only.
3. Build with `pio run -e usb-images`. This developer build temporarily replaces app0. On the matching layout, write only `.pio/build/usb-images/firmware.bin` at `0x10000` using esptool. Leave the bootloader, partition table, NVS and app1 intact.
4. With no media mounted, send `RAM NTFS` over UART at 115200 baud. This tests a 32 MiB NTFS fixture using flash and a PSRAM write cache. Wait for `RAM PASS`. Then connect a FAT32 test stick with more than 8 MiB free. Send `TEST 090c:1000 32212254720`, substituting your stick's lowercase ID and byte count, to test FAT12, FAT16, exFAT and ext4. Other drives can share these identifiers, so physically verify the stick first.
5. Wait for `ALL PASS`, send `EJECT` and wait for `EJECTED`. If interrupted, inspect the printed scratch filename before removing any leftover file.
6. Restore the saved app0 binary at the same offset and verify the dashboard and drive contents. Never distribute this test application as Storage OS.
