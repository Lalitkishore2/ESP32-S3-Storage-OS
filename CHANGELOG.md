# Changelog

## 2026-12-12 · Storage modes and USB compatibility

- Documented the three operating modes, project import workflow, board chooser, recovery steps and [original feature status](docs/EVOLUTION.md).
- Added experimental standalone filesystem adapters for exFAT and selected ext4 volumes. Both start read-only. NTFS remains read-only.
- Added bounded startup retries, per-stage diagnostics and read-only handling for USB IDs 152D:0578 and 0BC2:AB24.
- Corrected the SCSI command lengths in USB bulk-only transfers and zero-filled unused command bytes.
- Added tests for startup behavior, command construction and disposable read/write filesystem images.

## N16R8 storage overhaul

- Configured 16 MiB flash and 8 MiB OPI PSRAM, pinned build inputs, and removed the fixed COM port.
- Replaced embedded credentials with UART provisioning, NVS storage and protected hotspot file routes.
- Serialized USB teardown and I/O, added logical eject and separated page caches by media generation.
- Added checked page writeback, two-copy page recovery, staged binary uploads and a shared application SDK.
- Added optional signed OTA, UART recovery, offline tests, an HTTP benchmark harness, and CI firmware artifact generation.
- Retired simulated ELF and WASM, unauthenticated WebDAV, USB static website serving and unsupported benchmark claims.
