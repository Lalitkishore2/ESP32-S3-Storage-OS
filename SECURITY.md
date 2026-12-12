# Security

Rotate all Wi-Fi credentials that appeared in earlier revisions. Public Git history and existing firmware images can retain them. Treat flash backups as private.

## Network and sign-in

The network starts after physical UART provisioning. Anyone with UART access can change the settings. The default build stores credentials in unencrypted NVS.

- The standalone hotspot requires login. Use it only with trusted clients.
- On shared Wi-Fi, explicitly choosing public access with a blank dashboard password allows anonymous telemetry, directory listings and file downloads.
- The HTML shell loads publicly. The browser sends HTTP Basic credentials at login. API clients can send Basic credentials directly. Five failed attempts trigger a ten-second cooldown across the board.
- Each board keeps up to six sessions in memory. The host-only cookie uses `HttpOnly` and `SameSite=Strict`. Sessions expire after eight hours or on restart. Signing out revokes the current token.

HTTP exposes passwords and session cookies to network observers. Use a strong, unique password and a trusted network. The project viewer on port 8080 accepts dashboard sessions for the same hostname. Keep both ports under trusted firmware control.

## Drive permissions

A signed-in dashboard user or authenticated API client can enable changes remotely for the current mount. UART permission commands are also available. **All authenticated operators share write access for that mount.** Signing out only revokes the current session.

Write requests require `X-Storage-Request: 1` and the current `X-Storage-Generation`. The board checks for the same origin when a browser sends `Origin`. See the [HTTP API](docs/BUILD.md) for details.

Direct NTFS writes allow ordinary file creation, moves and deletion. Windows file permissions do not restrict dashboard users. Use trusted, backed-up sticks. [Protected USB enclosures](docs/STORAGE.md) remain read-only under Storage OS.

## Project privileges

Shared Wi-Fi permits authenticated project control, ejection and relaunch of a previously USB-approved image. Wireless OTA stays disabled on shared Wi-Fi. USB profiles supply data to the integrated firmware. Standalone applications and custom firmware control the hardware independently with full system privileges.

## Signed OTA

The default build omits the firmware routes. To enable them, put only a trusted ECDSA P-256 **public** key in ignored `include/ota_trust.h`. Keep the private signing key offline and outside this repository.

```cpp
#pragma once
static const char ota_public_key_pem[] = R"PEM(-----BEGIN PUBLIC KEY-----
<base64 public key>
-----END PUBLIC KEY-----
)PEM";
```

Flash this build over UART. Sign the exact next application image with ECDSA/SHA-256. Keep the same trusted public key in new firmware builds that should accept further updates.

```powershell
$image = '.pio/build/esp32-s3-devkitc-1/firmware.bin'
$sigFile = Join-Path $env:TEMP 'storage-hub-release.sig'
& openssl dgst -sha256 -sign C:/secure/offline-signing-private.pem -out $sigFile $image
if ($LASTEXITCODE -ne 0) { throw 'Signing failed' }
$sig = [Convert]::ToBase64String([IO.File]::ReadAllBytes($sigFile))
curl.exe --fail-with-body -u admin -X PUT -H 'X-Storage-Request: 1' -H "X-Firmware-Signature: $sig" --data-binary "@$image" http://192.168.4.1/api/firmware
```

After HTTP 201, use `curl.exe --fail-with-body -u admin -X POST -H 'X-Storage-Request: 1' http://192.168.4.1/api/firmware/boot`. Activation ejects USB, selects the inactive slot and reboots. On pending verification, the boot checks physical memory, the USB host, page cache and HTTP initialization. Keep UART available. Activation, health confirmation, and rollback of an unconfirmed image passed bench testing on the N16R8. [Espressif OTA and rollback](https://docs.espressif.com/projects/esp-idf/en/v4.4.7/esp32s3/api-reference/system/ota.html)

Signed OTA authenticates firmware while this application is running. It leaves eFuses, hardware Secure Boot, anti-rollback and flash encryption untouched. Treat those as separate provisioning choices.
