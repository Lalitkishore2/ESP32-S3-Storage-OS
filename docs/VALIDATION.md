# Validation results

| Firmware | PlatformIO flash usage | Static RAM | Binary size |
|---|---:|---:|---:|
| Baseline on the previous workspace, 8 MiB layout | 981,637 B | 94,428 B | — |
| Updated Storage Hub, N16R8 | 827,729 B | 64,396 B | 828,096 B |
| Standalone usb-inspect, N16R8 | 355,793 B | 39,504 B | 356,160 B |

The primary build reports 153,908 fewer bytes of flash usage and 30,032 fewer bytes of static RAM. The new profile changed the feature set as documented in the changelog. These are link-time measurements. Runtime heap, CPU and throughput were not measured.

- Both firmware profiles built successfully on Windows using PlatformIO Core 6.2.0 and Espressif32 7.0.1.
- An independent build with a temporary ECDSA P-256 public key compiled and linked the optional OTA path, and the generated image contained that public key. The test key was used for build verification only.
- The binary validation script checked all six partitions against the CSV, ESP-IDF partition checksum, boundaries, ESP32-S3 image headers and the 4 MiB slot limit for both profiles.
- Native storage tests passed under WSL with GCC, AddressSanitizer and UndefinedBehaviorSanitizer. They cover path restrictions, hash-chain deletion, duplicate and invalid page IDs, pinning in the table, failed sync and eviction, media generation, page corruption and short records, and staged binary file operations.
- Cppcheck 2.11 passed its warning, performance and portability checks for the active firmware source. Node accepted the embedded JavaScript and route validation. The targeted tracked-source check found no hardcoded Wi-Fi credential patterns.
- Windows listed Bluetooth serial ports only. No board was flashed or tested. CI is configured for GitHub Actions and local checks were run directly.

| Default firmware artifact | SHA-256 |
|---|---|
| Storage Hub firmware | `4d9512c396ef25cc7fb30735ad34f090e52cadea8912e632a72087af45c351fc` |
| Standalone firmware | `18439a4b568c30c20ccc241f9b53f370f83503215f0caaf3bd794457c562aa42` |
| Partition table for both | `df213a5db8bdf71f4744df0d33a2a61d481314d9aa5ec2b13835d5f3e0c10240` |

See [Hardware validation](HARDWARE_TESTS.md) for pending integration, rollback, fault and endurance tests.
