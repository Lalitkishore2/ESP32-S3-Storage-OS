# Original goals and current implementation

[Quick start](../README.md) · [Modes](MODES.md) · [Test evidence](VALIDATION.md) · [Historical audit](AUDIT.md)

The original goal was to share USB files over Wi-Fi, use PSRAM to support larger projects, and switch between storage and user applications. All three operating modes exist. Only **Integrated** keeps the Storage OS dashboard running alongside a project.

## What changed

| Original goal | Status | Current implementation and limits |
| --- | --- | --- |
| Wireless USB file manager | Implemented | One volume per board. Browse, filter, transfer, create directories, move, delete and eject. Batch actions run sequentially and can partially complete. |
| Storage while an app runs | Implemented in Integrated | The project worker runs on core 1. The web server and project share serialized disk access. Standalone firmware must initialize its own services. |
| Switch applications and return | Implemented | Slot 0 holds Storage OS. Slot 1 holds a USB-approved application or OTA backup. USB Inspect supports UART and BOOT return. Other apps need a return action or the matching installer. |
| General application loader | Limited | The importer rebuilds one compatible Arduino sketch. A USB `.hub` profile selects parameters for compiled code. Arbitrary binaries cannot run alongside Storage OS. |
| Runtime ELF, shared libraries, WebAssembly and cartridges | Absent | The historical loader included placeholders. No current runtime, sandbox, cartridge engine or embedded game framework ships. |
| Browser dashboard and project console | Implemented with limits | Port 80 serves files and controls. Port 8080 shows telemetry and recent logs. Imported sketches support line-based serial input. No arbitrary per-project web hosting or complete hardware UART emulation. |
| PSRAM and USB paging | Implemented for SDK pages | 512 × 4 KiB PSRAM slots, segmented LRU, indexed lookup and two-copy CRC records. File transfers use a separate stream. Applications request pages explicitly. |
| Transactional writes and crash recovery | Partial | Staged uploads, media generations, per-page recovery and software eject. No filesystem-wide journal or guarantee against power loss. |
| Network discovery | Revised | DHCP, one `storage.local` chooser and separate mDNS names replace the old fixed IP and NetBIOS setup. Use the IP fallback on networks without multicast. |
| WebDAV or a mapped Windows drive | Absent | The old unauthenticated service was retired. Use the browser or [HTTP API](BUILD.md#http-api). No SMB server is included. |
| USB formats and multiple disks | Partial | FAT, experimental exFAT and selected ext4, experimental direct NTFS writes and an optional legacy NTFS workspace. One native USB host and one mounted volume. No hub or simultaneous dual-drive mount on one board. |
| Secure provisioning and updates | Partial | Per-board credentials and sessions, optional guest reads, per-mount write authorization, image digest checks and opt-in signed OTA. HTTP and default NVS storage remain unencrypted. |
| Performance and reliability | Partial | 16 KiB transfer buffers, cached capacity, visibility-aware polling and a requested 240 MHz clock. No guaranteed speedup, boot-switch time, thermal endurance or sustained throughput. |
| Automated tests | Partial | CI builds both profiles, imports a sketch, checks images and tests disposable filesystems. Power interruption, sustained thermal load and physical media compatibility require hardware. |

## History worth reading

| Revision | Change |
| --- | --- |
| [1ac06c6](https://github.com/Lalitkishore2/ESP32-S3-Storage-OS/commit/1ac06c6) | USB host, memory manager, Wi-Fi dashboard and OTA layout |
| [7899795](https://github.com/Lalitkishore2/ESP32-S3-Storage-OS/commit/7899795) and [7fab575](https://github.com/Lalitkishore2/ESP32-S3-Storage-OS/commit/7fab575) | Early module experiments and page-table optimizations |
| [917210e](https://github.com/Lalitkishore2/ESP32-S3-Storage-OS/commit/917210e) and [73018e4](https://github.com/Lalitkishore2/ESP32-S3-Storage-OS/commit/73018e4) | Fixed-address baseline followed by the N16R8 rebuild |
| [bbe8f74](https://github.com/Lalitkishore2/ESP32-S3-Storage-OS/commit/bbe8f74) and [5560c95](https://github.com/Lalitkishore2/ESP32-S3-Storage-OS/commit/5560c95) | Browser flashing, NTFS reads, named boards and second-slot launch |
| [5f278d6](https://github.com/Lalitkishore2/ESP32-S3-Storage-OS/commit/5f278d6) and [8d049e1](https://github.com/Lalitkishore2/ESP32-S3-Storage-OS/commit/8d049e1) | Integrated mode, GPIO profiles, PlatformIO import and live serial I/O |
| [233c949](https://github.com/Lalitkishore2/ESP32-S3-Storage-OS/commit/233c949) | Initial exFAT reader and USB partition diagnostics |

## Remaining verification priorities

1. Verify compatible exFAT and ext4 writes on disposable physical drives, including clean remount and an independent filesystem check.
2. Test self-powered hard disks and record startup stage, USB ID, power supply, bridge and disk model. Stop on repeated abnormal noise.
3. Exercise interrupted transfers, power failure and prolonged combined project and storage load on expendable equipment.
4. Add encrypted transport and access-control tests before expanding network file services.
