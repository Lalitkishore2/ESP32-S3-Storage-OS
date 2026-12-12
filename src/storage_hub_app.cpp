#include "storage_hub_app.h"
#include "mm_manager.h"
#include "config.h"
#include <esp_ota_ops.h>

// Arduino's weak default confirms the OTA slot before setup(). Keep it
// pending until the application explicitly confirms its own health checks.
extern "C" bool verifyRollbackLater() { return true; }

bool StorageHubApp::begin() {
    const bool cache_ready = mm_init();
    const bool usb_ready = usb_msc_init();
    return cache_ready && usb_ready;
}

void StorageHubApp::poll() {
    static uint32_t last_flush;
    if (millis() - last_flush < MM_FLUSH_INTERVAL_MS) return;
    last_flush = millis();
    UsbStorageLock lock;
    if (lock && !usb_read_only() && mm_is_ready() && is_usb_mounted() && !mm_flush_all()) {
        Serial.println("[MM] Page flush failed.");
    }
}

bool StorageHubApp::eject() { return usb_eject(); }

bool StorageHubApp::returnToStorage() {
    const auto* running = esp_ota_get_running_partition();
    const auto* storage = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
        ESP_PARTITION_SUBTYPE_APP_OTA_0, "app0");
    if (!running || running->address != 0x410000 || !storage || storage->address != 0x10000)
        return false;
    UsbStorageLock lock;
    if (!lock || (is_usb_mounted() && !usb_eject())) return false;
    if (esp_ota_set_boot_partition(storage) != ESP_OK) return false;
    Serial.println("[APP] Returning to Storage OS.");
    Serial.flush();
    ESP.restart();
    return true;
}
