# Storage OS documentation

Start with the [board setup guide](../README.md) for wiring, installation and your first dashboard login.

## Using Storage OS

| Task | Guide |
| --- | --- |
| Choose a filesystem, troubleshoot power or enable writes | [USB storage](STORAGE.md) |
| Keep the dashboard available while running a sketch | [Operating modes](MODES.md) |
| Build a compatible Arduino project into Storage OS | [PlatformIO import](IMPORT.md) |
| Upgrade an older board or recover after flashing | [Migration](MIGRATION.md) |
| Configure access and understand firmware trust | [Security](../SECURITY.md) |

## Development and verification

- [Build instructions](BUILD.md) cover firmware, the installer, UART commands and the HTTP API.
- [Architecture](ARCHITECTURE.md) explains how the components fit together.
- [Automated tests](../test/README.md) run on a computer. [Hardware tests](HARDWARE_TESTS.md) use a real board.
- [Validation results](VALIDATION.md) record what was tested. Check the listed build and hardware before applying results to another setup.

## Repository map

| Location | Contents |
| --- | --- |
| [src](../src/) and [include](../include/README.md) | Firmware implementation and interfaces |
| [Filesystem drivers](../src/filesystems/README.md) | Driver sources, upstream credits and license terms |
| [NTFS port](../src/filesystems/ntfs3g/PORT.md) | ESP32-specific changes to NTFS support |
| [PlatformIO](../platformio.ini), [boards](../boards/) and [partitions](../partitions/) | Build environments, board definitions and flash layout |
| [Installer](../installer/) | Browser installation and provisioning |
| [Scripts](../scripts/) | Build helpers, import tools and checks |

## Project history

See the [changelog](../CHANGELOG.md) for changes, [feature history](EVOLUTION.md) for the original design goals and [audit notes](AUDIT.md) for earlier findings.
