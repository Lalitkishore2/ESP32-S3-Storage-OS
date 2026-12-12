# Drive compatibility and power

[Quick start](../README.md) · [Operating modes](MODES.md)

## Two drives on shared Wi-Fi

Use one native USB storage port per board. COM connects to the USB-to-serial bridge for programming and power. This firmware mounts one volume per board and does not support hubs. Use **Open another board** to open the storage.local chooser in a separate tab. Choose a different board ID and sign in there. If local name resolution is unavailable, open each board's IP address directly. Each board has independent permissions, eject controls and project state.

The drive panel lists MBR entries as hexadecimal type, starting sector and sector count. A small boot partition on a large stick can explain a capacity mismatch. The remaining space may belong to other partitions. Never repartition a drive without a verified backup.

## USB filesystem support

Use FAT32 for routine saves. Experimental exFAT and ext4 support is built into the board and requires no laptop filesystem service. Treat the connected disk as trusted. Anyone with dashboard access can read shared files regardless of desktop file permissions.

| Volume | Access |
| --- | --- |
| FAT12, FAT16, FAT32 | Read and optional write through the bundled ESP-IDF driver |
| exFAT | Read and optional write on compatible clean volumes. Built-in read-only fallback if the new driver cannot open the volume |
| ext4 | Read on a compatible clean whole device or the first MBR type 83 partition. Writes require a supported journal-free volume with metadata checksums and file types |
| NTFS | Read ordinary files. Experimental direct writes on compatible, clean NTFS 3.1 data sticks. Existing workspaces remain accessible. |

- Requires USB mass storage with 512-byte logical sectors and a capacity below 2 TiB.
- The reader supports standalone NTFS or exFAT, the first matching MBR type 07 partition, or the first matching Microsoft Basic Data partition on a standard GPT with 128-byte entries. EFI partitions are skipped on GPT.
- NTFS requires exact filenames. The reader limits record and index sizes to 4 KiB and names to 255 UTF-8 bytes. It skips system files, reparse points, sparse, compressed and encrypted files, DOS aliases and names with surrogate pairs. Complex extents and large directory trees may fail. Existing listing and transfer limits apply. NTFS free space is unknown.
- exFAT requires a clean version 1.0 volume with one FAT and a valid main boot checksum. Clusters over 16 MiB use the read-only reader.
- ext4 requires extents and 1, 2 or 4 KiB blocks. Unsupported layouts include GPT ext4, checksum seeds, encryption and volumes needing recovery. A Linux partition type alone cannot identify a filesystem. On a mounted stick with an MBR Linux partition, send **LINUX SECTOR 0** over COM at 115200 baud to read its first 512 bytes as hex. The offset is decimal and relative to the first type 83 partition. This local diagnostic cannot modify storage or recover files.
- The new file adapters use signed 32-bit offsets. Files exceeding 2 GiB minus one byte may prevent directory listing. Back up important files and use test media. Disconnecting during writes can corrupt data.
- BitLocker volumes and APFS are unsupported. The reader does not repair filesystems or replay journals. Safely eject media from the computer before use.
- Run **python scripts/test_volumes.py** on Linux with GCC, exfatprogs and e2fsprogs. It uses new temporary images and checks both filesystems after writes.

Run `python3 scripts/test_ntfs.py` on Linux with g++, sanitizers and ntfs-3g utilities. It builds disposable file images in a temporary directory. No hardware disk is needed.

## USB hard disks

Use the UART/COM connector for board power and the native USB connector for the enclosure. To try external board power, disconnect the laptop's COM cable and use a regulated 5 V USB wall supply there. Keep the dashboard on the same Wi-Fi network. A higher supply rating cannot guarantee adequate power through the board to a spinning disk. For a disk that cannot spin up reliably, use a self-powered SATA enclosure with a dedicated supply and USB bulk-only transport. Avoid tying two 5 V sources together.

The dashboard reports the USB vendor and product IDs, startup step, attempt, elapsed seconds, driver status and any reported SCSI sense codes. Initialization allows up to seven attempts with a 30-second retry window. An in-progress USB command may finish later. Missing media and explicit medium, hardware or illegal-command errors stop retries. Unplugging the enclosure cancels pending delays when the host receives the disconnect event.

USB bridges matching 152D:0578 or 0BC2:AB24 receive an initial 2.5-second settling delay. Storage OS restricts these bridge IDs to the sector-only NTFS or exFAT reader, including in hotspot mode. This also affects other enclosures reporting the same IDs. Write commands cannot unlock them. A failed mount never triggers formatting.

## Access and eject

Both network modes start with read-only dashboard access. Signed-in operators can control projects and eject media. For backed-up, write-capable media, choose **Enable writes** on the dashboard, use **Programs → Enable writes** in the installer or send `WRITE ON` at 115200 baud. Refresh the dashboard. Ejecting, changing drives, restarting or sending `WRITE OFF` revokes the permission. Guests stay read-only. Always eject through the dashboard before unplugging. The dashboard **Make read-only** button revokes network writes for all sessions. Authenticated API clients can POST to `/api/access?action=on`, `off` or `workspace` with `X-Storage-Request: 1` and `X-Storage-Generation` from current stats. Refresh stats after switching volumes. Use a trusted network because HTTP is unencrypted.

## Direct NTFS writes

The experimental direct writer runs NTFS-3G on the ESP32-S3 and works offline. Use only a trusted, backed-up data stick with 512-byte sectors and 4 KiB clusters. Avoid operating system disks, hibernated volumes and hard drives. Known protected USB enclosures remain read-only.

1. Safely eject the NTFS stick in Windows and connect it to the board's native USB port.
2. Sign in and verify that the dashboard shows **NTFS**. Choose **Enable writes** to work on ordinary files. No workspace file is required. If mounting fails, leave the drive read-only and check its health in Windows.
3. Upload a new file, download it for verification, or create folders. Use a different name if a file already exists. Moving regular files uses link and unlink operations, so interruption can leave two names. Directory moves, in-place editing and preserving Windows permissions are unsupported. Avoid compressed, sparse, encrypted, system and linked files. Treat the whole volume as shared.
4. Wait for transfers to finish and choose **Eject USB** before moving the stick to Windows. Interrupting writes or losing power can corrupt the filesystem.

For driver provenance and local test instructions see [the port notes](../src/filesystems/ntfs3g/PORT.md).

## NTFS workspace

Use only a trusted, backed-up NTFS 3.1 data stick with 512-byte sectors and 4 KiB clusters. Avoid system disks. The installer supplies a preallocated file containing an 8 MiB exFAT volume between two guard clusters. All new folders, uploads and deletions stay inside this file. Windows sees one container file. Download individual saves through the dashboard. While the workspace is open the firmware confines writes to its payload. To access ordinary files again, eject and reconnect the stick.

1. In the installer, open **Programs → Experimental NTFS workspace** and download the empty file. Copy it once to the root as `HUBSTORE.IMG` (8,396,800 bytes). Never overwrite a workspace that contains saves.
2. Safely eject from the computer and attach the stick to native USB. First check ordinary files on the dashboard. Stop any project and finish transfers.
3. Choose **Open NTFS workspace** on the dashboard, choose **Open workspace** in the USB installer or send `WRITE WORKSPACE` at 115200 baud. Refresh and confirm **NTFS workspace (exFAT)**. The dashboard now shows only the workspace.
4. Choose **Enable writes** or send `WRITE ON`. Upload and download a small test file. Start Integrated mode if needed. Finish transfers, stop the project and eject before removal.
5. Reconnect to return to ordinary NTFS browsing. Repeat steps 3 and 4 to resume saving. Replacing the workspace with a new download loses its contents.

Opening fails on unsupported geometry, nonzero volume flags, detected hibernation files, fragmented or incorrectly sized containers, missing guard signatures or incompatible allocation information. Protected bridge IDs remain blocked. The checks assume a trustworthy, consistent disk. They do not repair damage or protect against power loss. Keep an independent backup.
