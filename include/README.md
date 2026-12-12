# Firmware headers

Use these interfaces alongside their implementations in [src](../src/).

| Area | Headers |
| --- | --- |
| Board configuration and logging | [config.h](config.h), [sys_log.h](sys_log.h) |
| USB host and startup | [usb_msc.h](usb_msc.h), [usb_startup.h](usb_startup.h) |
| Storage access and paths | [storage_service.h](storage_service.h), [storage_path.h](storage_path.h), [ntfs_reader.h](ntfs_reader.h) |
| Page cache and I/O | [mm_manager.h](mm_manager.h), [mm_page_table.h](mm_page_table.h), [mm_io.h](mm_io.h), [mm_types.h](mm_types.h) |
| Applications and dashboard | [storage_hub_app.h](storage_hub_app.h), [project_mode.h](project_mode.h), [web_server.h](web_server.h) |
| Firmware updates | [ota_update.h](ota_update.h) |

The optional local `ota_trust.h` is ignored by Git. Follow the [signed OTA instructions](../SECURITY.md#signed-ota) and keep private keys outside the repository.
