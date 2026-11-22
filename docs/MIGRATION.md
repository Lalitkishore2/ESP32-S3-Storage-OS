# Migration and UART recovery

1. Copy external USB files to a PC and disconnect the drive. Save internal filesystem data through the old firmware where possible. The new partition layout moves the second app slot and internal filesystem.
2. Confirm the board port and physical capacity, then back up flash. Replace COMx with the verified UART port.

   ```powershell
   $py = "$HOME/.platformio/penv/Scripts/python.exe"
   $esptool = "$HOME/.platformio/packages/tool-esptoolpy/esptool.py"
   & $py $esptool --chip esp32s3 --port COMx flash_id
   & $py $esptool --chip esp32s3 --port COMx read_flash 0 0x1000000 flash-backup.bin
   Get-FileHash flash-backup.bin -Algorithm SHA256
   ```

3. Check that the backup has the expected size and keep it private. Clean migration from the earlier layout requires a manual flash erase followed by PlatformIO upload. Erasing clears NVS and all internal files. Use `& $py $esptool --chip esp32s3 --port COMx erase_flash` only after verifying the target and backup. Keep the USB drive disconnected.
4. On boot verify UART reports flash of 16,777,216 bytes and PSRAM of 8,388,608 bytes. Provision fresh credentials and restore individual data files as applicable.

Hold **BOOT**, tap **RESET/EN**, then release **BOOT** to enter ROM download mode. Recover by uploading the known-good N16R8 firmware over UART. If using raw release images, use the matched files at `0x0 bootloader.bin`, `0x8000 partitions.bin`, `0xE000 boot_app0.bin` and `0x10000 firmware.bin`. A normal same-layout upload preserves NVS. Restoring a whole backup at 0x0 also restores the earlier firmware and its old credentials. [Espressif ROM boot mode](https://docs.espressif.com/projects/esptool/en/release-v4/esp32s3/advanced-topics/boot-mode-selection.html)

Legacy station credentials, fixed LAN IP, mDNS, NetBIOS and WebDAV were retired. Use the hotspot IP. Upload changed from multipart to a raw PUT. Move and delete use query paths. Legacy runtime and firmware routes were retired in favor of signed stage-and-activate OTA. SDK apps move from `init()/loop()` and String storage helpers to `begin()/poll()` and binary streams. Old firmware ignores new .pa and .pb page records. Back up USB before rolling back.
