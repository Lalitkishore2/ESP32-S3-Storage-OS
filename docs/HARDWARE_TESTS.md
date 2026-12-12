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

Each run creates its own HUBTEST directory on the USB drive and removes its test data on completion. The script prompts for the admin password. It reports round-trip byte verification, latency distribution and throughput over Wi-Fi and USB combined. Use the 24- and 72-hour durations only on a disposable endurance drive. The validation report records the short-run throughput samples.
