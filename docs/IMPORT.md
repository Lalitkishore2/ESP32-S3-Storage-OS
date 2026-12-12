# Run a PlatformIO sketch alongside Storage OS

The importer builds one trusted Arduino project into a separate ESP32-S3 N16R8 firmware. The original source tree stays in place. Source compilation runs on your computer with PlatformIO Core. GitHub Pages handles USB flashing. The original source and the generated firmware stay local. Dependencies may be downloaded by PlatformIO.

## Windows

1. Open PowerShell in this repository. Run `.\Import-Project.ps1` and select the project's platformio.ini. For multiple environments use the command below. The helper uses the Python installation supplied with PlatformIO.
2. After a successful build, keep the file ending in .integrated.bin. The helper opens the output folder and the installer. If your browser lacks Web Serial, use desktop Chrome or Edge.
3. Back up your existing firmware. Stop any project, eject storage and unplug the drive. Use the COM cable. In **Install**, choose the combined file in **Integrated firmware**. Confirm the board ID before flashing. This replaces slot 0 and resets boot selection. Leave the Wi-Fi setup box clear to retain existing hub settings.
4. Sign in to the correct board. Select **Start integrated** and expand **Live console & setup**. Connect a backed-up drive to native USB. The file browser and console share the same dashboard. The secondary viewer on port 8080 displays output only.
5. For the included SerialEcho sample, send a line such as `hello`. The dashboard should show `Received: hello` and periodic heartbeats. Select **Stop project** to stop calling loop. To restore the built-in GPIO project, reinstall with the integrated field empty. When using Programs with a combined image in slot 0, first select the matching combined file on Install.

```powershell
.\Import-Project.ps1 -Project "C:\Projects\Weather" -Environment "s3"
```

With PlatformIO installed in the active Python environment, this command builds without opening a browser.

```shell
python scripts/import_project.py test/platformio/SerialEcho
```

## Compatibility

- Use ordinary Arduino ESP32 C++ projects with global setup and loop, standard src, include and lib directories, simple -D definitions and compatible registry dependencies. The N16R8 board layout and Arduino framework come from this repository. A simple .ino is treated as C++ and must provide its own declarations.
- Only the temporary copy redirects setup, loop and Serial. The worker runs on core 1 and yields between calls. Global constructors still execute at boot. Global variables and background tasks can survive a stop. The project must release hardware or use the manual callbacks for cleanup. Blocking code can delay stop or require recovery over COM.
- Avoid projects that start their own Wi-Fi, USB stack, OTA service, UART0, ports 80 or 8080, or use reserved pins. The importer catches some direct conflicts but cannot analyze all code or libraries. Review board pin assignments. Do not use untrusted code. PlatformIO libraries can execute build scripts and firmware has full access to the board.
- The serial adapter implements common Stream and Print operations, including println, printf and readStringUntil. It does not emulate hardware UART features, capture library output compiled outside the sketch, intercept raw printf or provide binary transport. The terminal accepts 1–120 bytes per submitted line and appends LF. It retains 12 short sanitized lines in RAM. HTTP is unencrypted. Avoid printing credentials or other sensitive data.
- Rebuild for each project. Ordinary precompiled binaries, ESP-IDF applications, custom build scripts and projects requiring exclusive control belong in standalone mode. A successful build does not establish electrical compatibility.

## Drive details and permissions

The dashboard reads the USB manufacturer and product strings when available, USB vendor and product IDs, logical sector size, physical capacity, filesystem type, mounted capacity, free space, cluster size and start sector. A bootable drive can show a small mounted volume on a much larger device. Capacity is reported by the USB controller and FAT volume geometry. NTFS free space remains unknown.

| Filesystem | Browse and download | File changes |
| --- | --- | --- |
| FAT12, FAT16, FAT32 when mounted by FatFs | Yes | Yes, subject to permissions and device write protection |
| Compatible NTFS | Yes, with the limitations in README | No |
| Compatible exFAT or ext4 | Experimental | Optional on supported volumes. See README for restrictions |
| APFS, encrypted volumes | Unsupported | Unsupported |

Shared Wi-Fi defaults to read-only. With a password and a trusted network, use **Programs → Enable writes** over COM for the current supported mount. The dashboard shows software permission. Physical write protection or a full disk can still prevent writes. Changing media or rebooting revokes access. Never format a disk to resolve a mount error.
