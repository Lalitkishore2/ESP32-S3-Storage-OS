# Changelog

## N16R8 storage overhaul

- Configured 16 MiB flash and 8 MiB OPI PSRAM, pinned build inputs, and removed the fixed COM port.
- Replaced embedded credentials with UART provisioning, NVS storage and protected hotspot file routes.
- Serialized USB teardown and I/O, added logical eject and separated page caches by media generation.
- Added checked page writeback, two-copy page recovery, staged binary uploads and a shared application SDK.
- Added optional signed OTA, UART recovery, offline tests, an HTTP benchmark harness, and CI firmware artifact generation.
- Retired simulated ELF and WASM, unauthenticated WebDAV, USB static website serving and unsupported benchmark claims.
