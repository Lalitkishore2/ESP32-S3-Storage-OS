# Embedded NTFS-3G sources

From [Tuxera NTFS-3G](https://github.com/tuxera/ntfs-3g/tree/bc39e0a2ade88d2fd6ab59435504e71ae45ce9a0), revision bc39e0a2ade88d2fd6ab59435504e71ae45ce9a0. Retain the file notices, COPYING and COPYING.LIB. The library includes GPL-covered code. Review licensing and source distribution requirements before publishing a combined firmware or installer.

The port groups the library headers and C sources together, excluding Unix and Windows I/O, ioctl and xattrs. Each C source includes the local configuration for ESP32 newlib and Linux tests. The embedded configuration disables most optional caches. The uncached lookup in dir.c converts the selected name and frees the Unicode buffer. The storage adapter and bounded device I/O are in ../nt_volume.c.

On ESP32, misc.c directs NTFS-3G allocations to PSRAM to leave internal memory available for USB and Wi-Fi. Use `python3 scripts/test_direct_ntfs.py` on Linux with GCC and ntfs-3g utilities. The test creates disposable images and does not open a block device.
