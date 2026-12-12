# Storage architecture

```mermaid
flowchart LR
  PC[Browser or HTTP client] --> Server[ESP-IDF HTTP task]
  Server --> Files[Shared file streams]
  Server --> OTA[Signed OTA to inactive slot]
  SDK[Arduino loop or SDK app] --> Files
  SDK --> Pages[PSRAM page cache and periodic writeback]
  Files --> Lock[USB lifecycle mutex]
  Pages --> Lock
  Events[USB host and MSC event tasks] --> Lock
  Server --> Worker[Integrated worker on core 1]
  Worker --> Files
  Lock --> FAT[FAT via ESP-IDF]
  Lock --> Extra[Experimental exFAT and ext4 adapters]
  Lock --> Reader[Read-only NTFS or exFAT reader]
  Lock --> Writer[NTFS-3G after write authorization]
  Writer --> USB
  FAT --> USB[One native USB mass-storage device]
  Extra --> USB
  Reader --> USB
```

Only one storage backend is active at a time. The [volume adapters](../src/filesystems/README.md) operate within the selected partition. Supported exFAT and ext4 volumes start in read-only mode and reopen on an authorized write transition. On [compatible NTFS volumes](STORAGE.md#direct-ntfs-writes), enabling writes switches from the sector reader to NTFS-3G. Locking the drive closes the writer and reloads the file table for the reader. Protected bridge IDs use the sector reader only.

Setup initializes the cache and USB event tasks independently of Wi-Fi and media. The mount task owns the VFS and device handle. File operations take the lifecycle mutex. Page operations take that mutex before the cache mutex. The callback marks physical removal immediately, and teardown waits for file handles to close. A partial driver cleanup error requires a reboot.

Page writeback runs in the application loop. The cache allocates 512 slots of 4 KiB in PSRAM. USB stores files and logical pages. It does not provide addressable RAM. The page format uses two records with a version, ID, generation, length and CRC32. A write preserves the newest valid copy while updating the other slot. A load selects the newest valid copy. Exact-length legacy .bin pages are readable until a versioned write. The scheme protects individual page records. FAT metadata damage, multi-file transactions and device flash-cache persistence remain outside its guarantee.

The web and SDK share binary file streams. Upload commits perform a file sync and close before rename. Interrupted transfers may leave temporary files in STGHUB. The pinned MSC driver's CTRL_SYNC acknowledges without issuing a device cache flush. Software eject therefore cannot prove that all data has reached the drive's nonvolatile media.
