# Security

Rotate all Wi-Fi credentials that appeared in earlier revisions. Public Git history and existing firmware images can retain them. Treat flash backups as private.

The network starts after physical UART provisioning. The default build stores credentials in unencrypted NVS. HTTP Basic provides no application-layer encryption, so use the hotspot with trusted clients only. The standalone hotspot requires login. In shared Wi-Fi mode, selecting public access with a blank dashboard password permits anonymous access to telemetry, directory listings and downloads. Shared Wi-Fi allows authenticated project control, eject, and relaunch of an already USB-approved image. A signed-in dashboard user or authenticated API client can enable file changes for one mount without physical access. UART permission commands are also available. [Protected USB enclosures](docs/STORAGE.md) remain read-only under Storage OS. Enabling direct NTFS writes lets authenticated users create, move and delete ordinary files. Windows file permissions do not restrict dashboard users. Use only trusted, backed-up data sticks. Standalone applications and custom firmware control the hardware independently. All authenticated operators on this board then have write access. Requests must include the current X-Storage-Generation. Wireless OTA remains disabled on shared Wi-Fi. The project viewer on port 8080 accepts a dashboard session for the same hostname. Keep both ports under trusted firmware control. USB profiles are data for the integrated firmware. Arbitrary standalone binaries have full system privileges. The HTML shell loads without credentials. The browser sends an explicit Basic header at login and receives a host-only HttpOnly, SameSite=Strict cookie. Six in-memory sessions per board expire after eight hours or on restart. Signing out revokes the current token. API clients can still send Basic directly. HTTP exposes both passwords and session cookies to network observers. Use a strong unique password to keep files private. Physical UART access permits changing these settings. Writes require the custom header and enforce the same origin when a browser supplies Origin. Five failed credential attempts trigger a ten-second device-wide cooldown.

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
