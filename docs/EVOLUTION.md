# Storage OS development and verification

| Revision | Intent and outcome |
| --- | --- |
| \`1ac06c6\` | The ESP32-S3 serves USB storage over Wi-Fi. The original design included a PSRAM page cache, browser file manager, WebDAV and boot recovery. |
| \`7899795\` through \`917210e\` | App loading, faster page lookups and network discovery were explored. The WebAssembly task slept in a loop. Loading bytes did not execute a module. A shared fixed IP also conflicts on multi-board networks. |
| \`73018e4\` through \`1ad8e3b\` | The N16R8 rebuild added a fixed partition layout, authenticated services, synchronized storage, staged writes and tested recovery. See [engineering audit](AUDIT.md) for the historical baseline. |
| \`bbe8f74\` through \`fdfb5f9\` | USB browser installation, per-board Wi-Fi and IDs, read-only NTFS, the local chooser and verified second-slot boot selection were added. |
| In-page sign-in | The chooser passes only the ID in a URL fragment. The target board issues its own session. Shared Wi-Fi defaults to read-only. Files appear first and diagnostics are available under Board details. |

## Verification

On the two N16R8 boards, Edge followed the chooser to both origins, rejected an incorrect password, accepted the correct one, kept the session on reload and required login again after sign-out. The checks used a desktop viewport and a phone-sized viewport with the board hostnames mapped to their previously verified LAN addresses. The new dashboard was tested without issuing file mutations. This does not establish write durability or sustained thermal performance.

Run \`python scripts/check_dashboard.py\` for script syntax, API coverage and routing tests. Use disposable images for native storage and NTFS tests. Reserve [hardware write tests](HARDWARE_TESTS.md) for backed-up FAT32 test media.

## Priorities recorded before the three-mode release

See [current implementation and limitations](MODES.md).

1. Add a trusted HTTPS deployment option and certificate enrollment before broadening network access. Never expose this HTTP server to the public internet.
2. Test interrupted uploads, physical removal and power loss on expendable media. Verify contents on another computer before enabling any additional write access.
3. Measure sustained transfer speed, temperature, power and upload latency under concurrent reads. CPU frequency alone cannot establish throughput.
4. Keep the verified native application slots as the execution model. Require an actual runtime with resource limits before offering sandboxed modules. WebDAV and additional filesystem formats each need their own authorization and corruption tests.
