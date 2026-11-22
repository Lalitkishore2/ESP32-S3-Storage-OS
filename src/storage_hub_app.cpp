#include "storage_hub_app.h"
#include "mm_manager.h"
#include "config.h"

bool StorageHubApp::begin() {
    const bool cache_ready = mm_init();
    const bool usb_ready = usb_msc_init();
    return cache_ready && usb_ready;
}

void StorageHubApp::poll() {
    static uint32_t last_flush;
    if (millis() - last_flush < MM_FLUSH_INTERVAL_MS) return;
    last_flush = millis();
    if (mm_is_ready() && is_usb_mounted() && !mm_flush_all()) {
        Serial.println("[MM] Page flush failed.");
    }
}

bool StorageHubApp::eject() { return usb_eject(); }
