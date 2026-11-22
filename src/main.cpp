#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <cstring>
#include <esp_flash.h>
#include <esp32s3/spiram.h>
#include <mbedtls/platform_util.h>
#include "config.h"
#include "mm_manager.h"
#include "ota_update.h"
#include "storage_hub_app.h"
#include "usb_msc.h"
#include "web_server.h"

namespace {
struct Credentials {
    char hotspot[64];
    char admin[64];
};

Credentials credentials{};
bool web_started;

bool valid_password(const char* value) {
    const size_t length = strnlen(value, 64);
    if (length < 16 || length > 63) return false;
    for (size_t i = 0; i < length; ++i) {
        if (value[i] < 33 || value[i] > 126) return false;
    }
    return true;
}

bool valid_credentials(const Credentials& value) {
    return valid_password(value.hotspot) && valid_password(value.admin) &&
           strcmp(value.hotspot, value.admin) != 0;
}

bool start_network() {
    if (!valid_credentials(credentials)) return false;
    char ssid[24];
    snprintf(ssid, sizeof(ssid), "Storage-%06lX",
             static_cast<unsigned long>(ESP.getEfuseMac() & 0xffffff));
    if (!WiFi.mode(WIFI_AP) || !WiFi.softAP(ssid, credentials.hotspot, AP_CHANNEL, false, 2)) {
        WiFi.mode(WIFI_OFF);
        Serial.println("[NET] Could not start hotspot.");
        return false;
    }
    if (!web_server_init(credentials.admin)) {
        WiFi.mode(WIFI_OFF);
        Serial.println("[NET] Could not start HTTP service.");
        return false;
    }
    Serial.printf("[NET] Join %s and open http://%s/ as admin.\n",
                  ssid, WiFi.softAPIP().toString().c_str());
    return true;
}

void poll_provisioning() {
    static char line[128];
    static size_t length;
    static bool overflow;
    while (Serial.available()) {
        const int ch = Serial.read();
        if (ch == '\r') continue;
        if (ch != '\n') {
            if (length < sizeof(line) - 1) line[length++] = ch;
            else overflow = true;
            continue;
        }

        line[length] = 0;
        char* separator = static_cast<char*>(memchr(line, ' ', length));
        if (!overflow && separator && !memchr(line, 0, length)) {
            *separator = 0;
            Credentials candidate{};
            strlcpy(candidate.hotspot, line, sizeof(candidate.hotspot));
            strlcpy(candidate.admin, separator + 1, sizeof(candidate.admin));
            if (strlen(line) <= 63 && strlen(separator + 1) <= 63 && valid_credentials(candidate)) {
                Preferences prefs;
                if (prefs.begin("storage-auth") &&
                    prefs.putBytes("credentials", &candidate, sizeof(candidate)) == sizeof(candidate)) {
                    credentials = candidate;
                    web_started = start_network();
                } else {
                    Serial.println("[NET] Could not save credentials.");
                }
            }
            mbedtls_platform_zeroize(&candidate, sizeof(candidate));
        }
        mbedtls_platform_zeroize(line, sizeof(line));
        length = 0;
        overflow = false;
        if (web_started) return;
        Serial.println("[NET] Provisioning incomplete. Enter two distinct 16-63 character passwords.");
    }
}
}

void setup() {
    Serial.begin(115200);
    WiFi.persistent(false);
    WiFi.mode(WIFI_OFF);
    uint32_t flash_size = 0;
    const auto flash_result = esp_flash_get_physical_size(nullptr, &flash_size);
    const size_t psram_size = psramFound() ? esp_spiram_get_size() : 0;
    Serial.printf("[SYS] Flash: %u bytes, PSRAM: %zu bytes\n", flash_size, psram_size);
    if (flash_result != ESP_OK) Serial.println("[SYS] Could not read physical flash capacity.");
    const bool storage_ready = StorageHubApp::begin();
    if (!storage_ready) Serial.println("[SYS] USB host or page cache initialization failed.");

    Preferences prefs;
    if (prefs.begin("storage-auth", true) &&
        prefs.getBytesLength("credentials") == sizeof(credentials)) {
        if (prefs.getBytes("credentials", &credentials, sizeof(credentials)) != sizeof(credentials)) {
            credentials = {};
        }
    }
    prefs.end();
    web_started = start_network();
    ota_confirm_boot(storage_ready && web_started &&
                     flash_result == ESP_OK && flash_size == 16 * 1024 * 1024 &&
                     psram_size == 8 * 1024 * 1024);
    if (!web_started) {
        Serial.println("[NET] Over UART, send hotspot-password SPACE admin-password then Enter.");
    }
}

void loop() {
    if (!web_started) poll_provisioning();

    StorageHubApp::poll();
    delay(2);
}
