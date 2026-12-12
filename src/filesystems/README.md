# Standalone filesystem adapters

Storage OS serializes one mounted volume with UsbStorageLock. The VFS adapter in volume.c translates the subset of POSIX used by Storage OS. Sector callbacks enforce slice boundaries and a read-only gate. A write-mode transition unmounts and reopens the same slice.

- ex contains [FatFs R0.16](https://elm-chan.org/fsw/ff/arc/ff16.zip) with private symbol names, UTF-8 long names, code page 850, exFAT support, no RTC and no formatting API. See the copyright and license in ff.c.
- ext contains [lwext4 b2d8fe0](https://github.com/gkostka/lwext4/tree/b2d8fe025940cf4091fc40334aedd64d56034cdc) with default configuration, system open flags, debug printing, debug asserts and journaling disabled. Partitioning and formatting implementations are omitted. See ext/LICENSE and individual files for licensing.

- ntfs3g contains the [embedded NTFS-3G port](ntfs3g/PORT.md). The native write adapter in nt_volume.c is used only after explicit write enablement.

These adapters are experimental. A successful image test does not establish power-loss resilience, support for every feature combination, or compatibility with arbitrary USB bridges.
