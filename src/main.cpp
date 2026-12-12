#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <cstring>
#include <esp_flash.h>
#include <esp_ota_ops.h>
#include <esp32s3/spiram.h>
#include <mbedtls/platform_util.h>
#include "config.h"
#include "mm_manager.h"
#include "ota_update.h"
#include "storage_hub_app.h"
#include "usb_msc.h"
#include "web_server.h"
#include "project_mode.h"

namespace {
struct Credentials {
    char hotspot[64];
    char admin[64];
};

Credentials credentials{};
bool web_started;
char hostname[32];
char device_id[17];
struct Station {
    char ssid[33];
    char key[64];
    char admin[64];
    // Append fields so the old 161-byte NVS record can be read unchanged.
    char user[21];
    uint8_t directory;
};
static_assert(offsetof(Station, user) == 161, "Legacy station layout changed");
Station station{};
bool station_mode;
uint32_t last_attempt;
IPAddress announced;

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
    const char* ssid = hostname;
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

bool valid_user(const char* id) {
    const size_t n = strnlen(id, 21);
    if (!n || n > 20 || id[0] == '-' || id[n - 1] == '-') return false;
    return strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789-") == n;
}

bool valid_station(const Station& value) {
    const auto n = strnlen(value.key, sizeof(value.key));
    const size_t admin = strnlen(value.admin, sizeof(value.admin));
    return value.directory <= 1 && (!value.user[0] ? !value.directory : valid_user(value.user)) &&
           value.ssid[0] && strnlen(value.ssid, sizeof(value.ssid)) <= 32 &&
           (n == 0 || (n >= 8 && n <= 63)) && admin <= 63 &&
           !strpbrk(value.admin, "\t\r\n");
}

void report_identity() {
    const bool online = station_mode && web_started && WiFi.isConnected();
    Serial.printf("[ACCESS] %s\n", station_mode && !station.admin[0] ? "guest" : "private");
    Serial.printf("[HUB2] %s %s %s %s\n", device_id, hostname,
                  online ? WiFi.localIP().toString().c_str() : "offline",
                  station.user[0] ? station.user : "admin");
}

void report_station() {
    report_identity();
    Serial.printf("[NET] %s.local http://%s/\n", hostname, WiFi.localIP().toString().c_str());
}

void poll_station() {
    if (WiFi.status() != WL_CONNECTED || !uint32_t(WiFi.localIP())) {
        announced = IPAddress();
        if (millis() - last_attempt >= 20000) {
            last_attempt = millis();
            WiFi.reconnect();
        }
        return;
    }
    if (!web_started) web_started = web_server_init(station.admin, true,
        station.user[0] ? station.user : "admin", station.directory);
    if (web_started && announced != WiFi.localIP()) {
        announced = WiFi.localIP();
        static bool mdns_started;
        if (mdns_started) MDNS.end();
        mdns_started = MDNS.begin(hostname);
        if (mdns_started) MDNS.addService("http", "tcp", 80);
        report_station();
    }
}

bool save_station(char* ssid, bool public_read, bool named) {
    Station next{};
    if (named) {
        // USER / GUEST, login ID, main-board flag, SSID, key, password.
        char* flag = strchr(ssid, '\t');
        if (!flag) return false;
        *flag++ = 0;
        if (!valid_user(ssid) || (*flag != '0' && *flag != '1') || flag[1] != '\t') return false;
        strcpy(next.user, ssid);
        next.directory = *flag == '1';
        ssid = flag + 2;
    }
    char* key = strchr(ssid, '\t');
    if (!key) return false;
    *key++ = 0;
    char* admin = strchr(key, '\t');
    if (!admin) return false;
    *admin++ = 0;
    // An incomplete password-bearing STA command must never disable login.
    if (public_read != (*admin == 0)) return false;
    if (strlen(ssid) > 32 || strlen(key) > 63 || strlen(admin) > 63) return false;
    strcpy(next.ssid, ssid);
    strcpy(next.key, key);
    strcpy(next.admin, admin);
    Preferences prefs;
    bool saved = valid_station(next) && prefs.begin("storage-auth") &&
                 prefs.putBytes("station", &next, sizeof(next)) == sizeof(next);
    mbedtls_platform_zeroize(&next, sizeof(next));
    return saved;
}

void poll_provisioning() {
    static char line[208];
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
        const bool complete = !overflow && !memchr(line, 0, length);
        const bool named = !strncmp(line, "USER\t", 5) || !strncmp(line, "GUEST\t", 6);
        if (complete && !strcmp(line, "STATUS")) {
            report_identity();
            if (!station_mode || !web_started || !WiFi.isConnected()) Serial.printf("[NET] %s %s\n", hostname, station_mode ? "connecting" : "setup");
        } else if (complete && !strncmp(line, "RUN\t", 4)) {
            if (standalone_select(line + 4)) {
                Serial.println("[APP] Starting app1.");
                Serial.flush();
                ESP.restart();
            } else Serial.println("[APP] Refused. Stop the project and check the image.");
        } else if (complete && !strncmp(line, "LINUX SECTOR ", 13)) {
            usb_inspect_sector(line+13);
        } else if (complete && !strcmp(line, "STORAGE")) {
            Serial.println(project_stop() ? "[APP] Storage requested." : "[APP] Busy.");
        } else if (complete && !strcmp(line, "WRITE WORKSPACE")) {
            Serial.println(project_idle() && usb_open_workspace()
                ? "[APP] Workspace opened read-only. Send WRITE ON to enable saves."
                : "[APP] Workspace unavailable. Stop projects and check HUBSTORE.IMG on a supported NTFS stick.");
        } else if (complete && (!strcmp(line, "WRITE ON") || !strcmp(line, "WRITE OFF"))) {
            bool enable = !strcmp(line, "WRITE ON");
            if (!project_enable_write(enable)) Serial.println("[APP] This volume cannot change write mode.");
            else Serial.println(enable ? "[APP] Writes enabled for this mount." : "[APP] Writes disabled.");
        } else if (complete && (named || !strncmp(line, "STA\t", 4) || !strncmp(line, "PUBLIC\t", 7))) {
            const bool public_read = line[0] == 'P' || line[0] == 'G';
            char* separator_tab = strchr(line, '\t');
            UsbStorageLock lock;
            if (!lock || (is_usb_mounted() && !usb_eject())) {
                Serial.println("[NET] USB busy. Try again.");
            } else if (save_station(separator_tab + 1, public_read, named)) {
                Serial.println("[NET] Settings saved. Restarting.");
                Serial.flush();
                ESP.restart();
            } else Serial.println("[NET] Invalid settings or NVS error.");
        } else if (!station_mode && !web_started && complete && separator && !strchr(line, '\t')) {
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
        return;
    }
}
}

void setup() {
    Serial.begin(115200);
    // Use the rated clock. Leave brownout, watchdog and hardware protections intact.
    if (getCpuFrequencyMhz() != 240 && !setCpuFrequencyMhz(240))
        Serial.println("[SYS] Could not select 240 MHz.");
    Serial.printf("[SYS] Storage mode, CPU %u MHz\n", getCpuFrequencyMhz());
    WiFi.persistent(false);
    WiFi.mode(WIFI_OFF);
    uint32_t flash_size = 0;
    const auto flash_result = esp_flash_get_physical_size(nullptr, &flash_size);
    const size_t psram_size = psramFound() ? esp_spiram_get_size() : 0;
    Serial.printf("[SYS] Flash: %u bytes, PSRAM: %zu bytes\n", flash_size, psram_size);
    if (flash_result != ESP_OK) Serial.println("[SYS] Could not read physical flash capacity.");
    const bool storage_ready = StorageHubApp::begin();
    if (!storage_ready) Serial.println("[SYS] USB host or page cache initialization failed.");

    if (storage_ready) project_init();
    uint8_t mac[6]{};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(hostname, sizeof(hostname), "hub-%02x%02x%02x%02x%02x%02x",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    strlcpy(device_id, hostname, sizeof(device_id));
    Preferences prefs;
    const bool stored = prefs.begin("storage-auth", true);
    const size_t length = stored ? prefs.getBytesLength("station") : 0;
    if ((length == sizeof(station) || length == offsetof(Station, user)) &&
        prefs.getBytes("station", &station, length) == length) {
        station_mode = valid_station(station);
    }
    if (!station_mode) station = {};
    if (station.directory) strlcpy(hostname, "storage", sizeof(hostname));
    else if (station.user[0]) snprintf(hostname, sizeof(hostname), "storage-%s", station.user);
    WiFi.setHostname(hostname);
    if (stored && !station_mode &&
        prefs.getBytesLength("credentials") == sizeof(credentials)) {
        if (prefs.getBytes("credentials", &credentials, sizeof(credentials)) != sizeof(credentials)) {
            credentials = {};
        }
    }
    prefs.end();
    if (station_mode) {
        WiFi.mode(WIFI_STA);
        WiFi.setAutoReconnect(true);
        WiFi.setSleep(false);
        WiFi.begin(station.ssid, *station.key ? station.key : nullptr);
        last_attempt = millis();
        Serial.printf("[NET] %s connecting\n", hostname);
        while (!web_started && millis() - last_attempt < 12000) {
            poll_station();
            delay(100);
        }
    } else {
        web_started = start_network();
    }
    ota_confirm_boot(storage_ready && web_started &&
                     flash_result == ESP_OK && flash_size == 16 * 1024 * 1024 &&
                     psram_size == 8 * 1024 * 1024);
    if (!station_mode && !web_started) {
        Serial.println("[NET] Over UART, send hotspot-password SPACE admin-password then Enter.");
    }
}

void loop() {
    poll_provisioning();
    if (station_mode) poll_station();

    StorageHubApp::poll();
    delay(2);
}
