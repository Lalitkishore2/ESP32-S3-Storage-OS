#include "storage_hub_app.h"
#include <Arduino.h>

// Place a small /inspect.bin on a backed-up FAT USB volume before inserting it.
void setup() {
    Serial.begin(115200);
    pinMode(0, INPUT_PULLUP);
    Serial.println("[APP] USB Inspect running. Release BOOT after holding for two seconds to return.");
    if (!StorageHubApp::begin()) Serial.println("USB host or page cache init failed.");
}

void loop() {
    StorageHubApp::poll();
    static uint32_t inspected_generation;
    if (is_usb_mounted() && usb_media_generation() != inspected_generation) {
        inspected_generation = usb_media_generation();
        StorageReader file;
        auto status = file.open("/inspect.bin");
        if (status == StorageStatus::Ok) {
            uint8_t bytes[16];
            const auto result = file.read(bytes, sizeof(bytes));
            status = file.close();
            if (result.status == StorageStatus::Ok && status == StorageStatus::Ok) {
                Serial.printf("inspect.bin, first %u bytes:", result.bytes);
                for (size_t i = 0; i < result.bytes; ++i) Serial.printf(" %02X", bytes[i]);
                Serial.println();
            } else {
                Serial.println("Read or close failed.");
            }
        } else {
            Serial.printf("Could not open inspect.bin (status %d).\n", static_cast<int>(status));
        }
    }
    static uint32_t held;
    const int command = Serial.available() ? Serial.read() : -1;
    if (digitalRead(0) == LOW) {
        if (!held) held = millis();
    } else {
        if ((held && millis() - held >= 2000) || command == 'r') {
            if (!StorageHubApp::returnToStorage()) Serial.println("[APP] Return unavailable.");
        }
        held = 0;
    }
    if (command == 'e') {
        Serial.println(StorageHubApp::eject() ? "Unmounted. Remove drive." : "Eject failed.");
    }
    delay(20);
}
