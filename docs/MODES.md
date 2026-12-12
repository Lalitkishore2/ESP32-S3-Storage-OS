# Storage OS modes on ESP32-S3 N16R8

Use a unique dashboard ID and password on a trusted local network. The board chooser depends on the primary board running Storage OS. If the primary runs a standalone app, open the other board directly by hostname or IP.

## Storage and integrated modes

The main HTTP service runs on core 0. A cooperative worker on core 1 sleeps until requested. FreeRTOS and USB tasks continue to run. The CPU requests 240 MHz. Idle cores are available to the scheduler.

1. Open the dashboard and choose **Start integrated**. The standard build reads BOOT on GPIO 0 once a second. Avoid holding BOOT during reset. The console keeps the latest 12 lines in RAM.
2. Open **Live project** on port 8080 in the same browser, using the same hostname. It shares the signed-in session. The viewer shows GPIO samples and project logs. It does not serve untrusted HTML from a drive.
3. Connect supported media to native USB. Use **Read in project** beside a file. The worker reads up to 512 bytes with StorageReader and logs the byte count and FNV-1a checksum. This is a diagnostic checksum. File handles and the USB lifecycle share a recursive lock. Transfers serialize disk access, and long transfers can cause a busy response.
4. Select **Stop project** to release project resources without rebooting. The UART command STORAGE also requests a stop. Normal resets resume a saved profile from NVS. A panic or watchdog recovery boot skips automatic start and attempts to clear it.
5. Writes start disabled. Use **Enable writes** in the dashboard or send `WRITE ON` over COM for [supported, backed-up volumes](STORAGE.md). Select files for sequential upload, move, delete or download. The browser may request permission for multiple downloads. Direct download streams a single file. Batch downloads buffer individual files in browser memory. Operations stop on failure and earlier successful changes remain. Verify completed transfers before ejecting.

### USB profiles

Create /apps on a spare drive. Save a plain ASCII file there named sensor.hub with this single line.

```text
HUB1 4 1000
```

Choose **USB projects → Run profile**. GPIO 0 uses its pull-up. GPIO 4 through 7 are inputs for externally driven logic. The sampling period is 250–60000 milliseconds. Use filenames up to 47 ASCII characters with letters, digits, spaces, hyphens, underscores and periods. Profile files must fit in 47 bytes. The selected pin, period and name persist on the board even when the stick is removed. Profiles configure compiled code. They do not execute scripts or binaries.

### Importing Arduino source

For compatible existing projects, use the [PlatformIO importer](IMPORT.md). Its combined firmware uses the imported sketch in place of GPIO profiles. The standard firmware keeps the profile picker.

### Integrating a native project

Add a C++ file to src and override the three weak callbacks declared in include/project_mode.h. Rebuild the Storage OS profile. Do not start another USB host or Wi-Fi server. Keep callbacks bounded, communicate through project_log, and close StorageReader or StagedStorageFile handles on the same worker before returning. Trusted application code can write FAT data through the SDK independently of browser permissions. Use it only with authorized media.

```cpp
#include <Arduino.h>
#include "project_mode.h"

bool integrated_begin(unsigned pin) {
    pinMode(pin, pin == 0 ? INPUT_PULLUP : INPUT);
    return true;
}
void integrated_tick(unsigned pin) {
    project_log(digitalRead(pin) ? "Input high" : "Input low");
}
void integrated_end() {
    // Release any peripherals your project acquired.
}
```

There is one compiled callback set per firmware build. This is cooperative execution without process isolation. A blocking callback can delay stop. The viewer is a standard console and telemetry page. Custom application frontends require firmware changes.

## Standalone

Stop the integrated project, eject and unplug storage. Install a trusted application using the USB installer's Programs tab. It replaces the second slot and any OTA backup. The UART approval records the application's image digest in NVS. The dashboard can subsequently select that image only after the board rechecks its digest. A digest verifies correspondence with the approved image, not publisher identity.

Slot 1 replaces slot 0 at runtime. USB Inspect initializes the storage SDK and reads /inspect.bin when available. Send r at 115200 baud or hold BOOT for two seconds and release to return. Other apps can call StorageHubApp::returnToStorage(). If the project has no return action, unplug storage and use **Programs → Return to Storage OS** in the matching installer. Keep a copy of that installer. It checks the exact slot 0 image and layout before writing boot selection.

## Test boundary

Use disposable media and verify which partition mounted before enabling writes. A bootable USB stick may expose only its small boot volume. The dashboard does not select arbitrary partitions. No automatic repartitioning or formatting is performed.

## Earlier GPIO and FAT boot-volume tests

For the current build, see [the latest mode checks](VALIDATION.md).

Both N16R8 boards passed storage, integrated and standalone switching. The GPIO monitor resumed after a UART reset. Edge showed live telemetry on port 8080 and a separate authenticated file manager. An incorrect image digest was rejected. USB Inspect started in slot 1, stayed there after reset, returned over UART, and launched again via the approved image action. Both boards finished in slot 0 at 240 MHz.

The same V1 test stick was used on each board in turn. Only a 5 MiB FAT boot volume was visible. The worker checksum matched the first 512 bytes of a repeated 385,024-byte HTTP download. Both boards loaded a temporary 500 ms USB profile and passed 64 KiB binary upload, conflict rejection, stale-generation rejection, move, download, delete and cleanup. Edge also verified two-file upload, filtering, project read, batch downloads with content checks, move and delete. Writes were disabled and the stick was safely ejected. These tests did not exercise the hard disk, thermal endurance, destructive failure injection or third-party firmware.

For a read-only file check on a test board running the default built-in monitor firmware, start in Storage mode and use the following command. Omit the file argument for a lifecycle-only check. The script starts and stops the integrated project and prompts for the dashboard password.

```powershell
python scripts/test_project_mode.py storage.local office --file /test.bin
```
