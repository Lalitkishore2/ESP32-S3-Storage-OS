#include "project_mode.h"
#include "storage_service.h"
#include "storage_path.h"
#include <Arduino.h>
#include <Preferences.h>
#include <esp_ota_ops.h>
#include <atomic>
#include <cstring>
#include <mutex>

namespace {
struct Profile {
    char name[48];
    unsigned pin;
    unsigned period;
};
enum class State { Storage, Starting, Running, Stopping };
State state = State::Storage;
std::mutex guard;
Profile selected{};
TaskHandle_t worker;
char pending[280];
uint32_t media;
uint32_t ticks;
char lines[12][100];
unsigned cursor;
std::atomic<uint32_t> enabled_generation{0};

bool valid(const Profile& p) {
    size_t n = strnlen(p.name, sizeof(p.name));
    return n && n < sizeof(p.name) &&
        strspn(p.name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-. ") == n &&
        (p.pin == 0 || (p.pin >= 4 && p.pin <= 7)) && p.period >= 250 && p.period <= 60000;
}

bool persist(const Profile& p) {
    Preferences prefs;
    return prefs.begin("hub-mode", false) && prefs.putBytes("profile", &p, sizeof(p)) == sizeof(p);
}

bool activate(const Profile& p) {
    std::lock_guard<std::mutex> lock(guard);
    if (!worker || state != State::Storage || !valid(p)) return false;
    selected = p;
    state = State::Starting;
    ticks = cursor = 0;
    xTaskNotifyGive(worker);
    return true;
}

void inspect(const char* path, uint32_t generation) {
    StorageReader file;
    if (generation != usb_media_generation() || file.open(path) != StorageStatus::Ok) {
        project_log("Read failed or media changed");
        return;
    }
    uint8_t bytes[512];
    auto r = file.read(bytes, sizeof(bytes));
    if (file.close() != StorageStatus::Ok || r.status != StorageStatus::Ok) {
        project_log("USB read failed");
        return;
    }
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < r.bytes; ++i) hash = (hash ^ bytes[i]) * 16777619u;
    char line[72];
    snprintf(line, sizeof(line), "USB read %u bytes, FNV-1a %08x", unsigned(r.bytes), unsigned(hash));
    project_log(line);
}

void execute(void*) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        Profile p;
        {
            std::lock_guard<std::mutex> lock(guard);
            if (state != State::Starting) continue;
            p = selected;
        }
        bool ok = integrated_begin(p.pin);
        if (ok) {
            integrated_tick(p.pin);
            ok = persist(p);
        }
        if (ok) {
            project_log("Integrated project started on core 1");
            std::lock_guard<std::mutex> lock(guard);
            state = State::Running;
            ticks = 1;
        } else project_log("Project initialization or save failed");
        while (ok) {
            const bool wake = ulTaskNotifyTake(pdTRUE, integrated_name() ? 1 : pdMS_TO_TICKS(p.period));
            char path[sizeof(pending)];
            uint32_t generation;
            {
                std::lock_guard<std::mutex> lock(guard);
                if (state != State::Running) break;
                strlcpy(path, pending, sizeof(path));
                pending[0] = 0;
                generation = media;
            }
            if (*path) inspect(path, generation);
            if (!wake) {
                integrated_tick(p.pin);
                std::lock_guard<std::mutex> lock(guard);
                ++ticks;
            }
        }
        integrated_end();
        project_log("Storage mode");
        std::lock_guard<std::mutex> lock(guard);
        state = State::Storage;
        selected = {};
        pending[0] = 0;
    }
}
}

const char* __attribute__((weak)) integrated_name() { return nullptr; }
bool __attribute__((weak)) integrated_input(const char*) { return false; }

bool project_input(const char* line) {
    std::lock_guard<std::mutex> lock(guard);
    return integrated_name() && (state == State::Running || state == State::Starting) && integrated_input(line);
}

bool __attribute__((weak)) integrated_begin(unsigned pin) {
    pinMode(pin, pin == 0 ? INPUT_PULLUP : INPUT);
    return true;
}
void __attribute__((weak)) integrated_tick(unsigned pin) {
    char value[64];
    snprintf(value, sizeof(value), "GPIO %u = %d | USB %s", pin, digitalRead(pin), usb_mount_state());
    project_log(value);
}
void __attribute__((weak)) integrated_end() {}

void project_log(const char* message) {
    char line[100];
    snprintf(line, sizeof(line), "%lus  %.77s", millis()/1000, message);
    for (char* c = line; *c; ++c)
        if (*c < 32 || *c == '"' || *c == '\\') *c = ' ';
    Serial.printf("[PROJECT] %s\n", line);
    std::lock_guard<std::mutex> lock(guard);
    strlcpy(lines[cursor++ % 12], line, sizeof(lines[0]));
}

void project_init() {
    if (xTaskCreatePinnedToCore(execute, "hub_project", 8192, nullptr, 1, &worker, 1) != pdPASS) {
        project_log("Worker unavailable");
        return;
    }
    Preferences prefs;
    Profile saved{};
    if (!prefs.begin("hub-mode", true) || prefs.getBytesLength("profile") != sizeof(saved) ||
        prefs.getBytes("profile", &saved, sizeof(saved)) != sizeof(saved) || !valid(saved)) return;
    const char* sketch = integrated_name();
    if (sketch) {
        if (strcmp(saved.name, sketch) != 0) return;
    } else if (strcmp(saved.name, "GPIO monitor") && !strstr(saved.name, ".hub")) return;
    const auto reason = esp_reset_reason();
    if (reason != ESP_RST_POWERON && reason != ESP_RST_SW && reason != ESP_RST_EXT) {
        persist({});
        project_log("Recovery boot, automatic start cleared");
        return;
    }
    activate(saved);
}

bool project_start(const char* name) {
    Profile p{"GPIO monitor", 0, 1000};
    if (const char* sketch = integrated_name()) {
        if (name && *name) return false;
        strlcpy(p.name, sketch, sizeof(p.name));
    } else if (name && *name) {
        if (strlcpy(p.name, name, sizeof(p.name)) >= sizeof(p.name) || !valid(p)) return false;
        const char* ext = strrchr(name, '.');
        if (!ext || strcasecmp(ext, ".hub")) return false;
        char path[64], config[48]{};
        snprintf(path, sizeof(path), "/apps/%s", name);
        StorageReader file;
        if (file.open(path) != StorageStatus::Ok || !file.size() || file.size() >= sizeof(config)) return false;
        auto r = file.read(config, file.size());
        char tail;
        if (r.status != StorageStatus::Ok || r.bytes != file.size() || strlen(config) != r.bytes ||
            sscanf(config, "HUB1 %1u %5u %c", &p.pin, &p.period, &tail) != 2) return false;
    }
    return activate(p);
}

bool project_stop() {
    std::lock_guard<std::mutex> lock(guard);
    if (state == State::Storage) return true;
    if (state != State::Running || !persist({})) return false;
    state = State::Stopping;
    xTaskNotifyGive(worker);
    return true;
}

bool project_idle() {
    std::lock_guard<std::mutex> lock(guard);
    return state == State::Storage;
}

bool project_read(const char* path) {
    char safe[280];
    if (!sanitize_storage_user_path(path, safe, sizeof(safe), false)) return false;
    std::lock_guard<std::mutex> lock(guard);
    if (!is_usb_mounted() || state != State::Running || *pending) return false;
    media = usb_media_generation();
    strlcpy(pending, path, sizeof(pending));
    xTaskNotifyGive(worker);
    return true;
}

bool project_enable_write(bool enable) {
    UsbStorageLock lock;
    if (!lock || (enable && !is_usb_mounted()) || !usb_set_write(enable)) return false;
    enabled_generation.store(enable ? usb_media_generation() : 0);
    return true;
}

bool project_can_write() {
    const auto gen = enabled_generation.load();
    return gen && gen == usb_media_generation() && is_usb_mounted();
}

void project_status(char* out, size_t length) {
    const bool ready = standalone_available();
    std::lock_guard<std::mutex> lock(guard);
    const char* modes[] = {"storage","starting","integrated","stopping"};
    char log[1280]{};
    for (unsigned i = cursor > 12 ? cursor - 12 : 0; i < cursor; ++i) {
        strlcat(log, lines[i % 12], sizeof(log));
        strlcat(log, "\\n", sizeof(log));
    }
    snprintf(out, length,
        "{\"sketch\":\"%s\",\"mode\":\"%s\",\"name\":\"%s\",\"pin\":%u,\"period\":%u,\"ticks\":%u,\"standalone\":%s,\"log\":\"%s\"}",
        integrated_name() ? integrated_name() : "", modes[static_cast<unsigned>(state)], selected.name, selected.pin, selected.period,
        unsigned(ticks), ready ? "true" : "false", log);
}

// Only physical UART can authorize a new image. The dashboard may replay
// that exact image after verifying the installed partition again.
bool standalone_available() {
    Preferences prefs;
    return prefs.begin("hub-mode", true) && prefs.getBytesLength("approved") == 32;
}

bool standalone_select(const char* usb_digest) {
    if (!project_idle()) return false;
    const auto* running = esp_ota_get_running_partition();
    const auto* target = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
        ESP_PARTITION_SUBTYPE_APP_OTA_1, "app1");
    uint8_t digest[32];
    if (!running || running->address != 0x10000 || !target || target->address != 0x410000 ||
        target->size != 0x400000 || esp_partition_get_sha256(target, digest) != ESP_OK) return false;
    Preferences prefs;
    if (!prefs.begin("hub-mode", false)) return false;
    if (usb_digest) {
        char hex[65];
        for (unsigned i = 0; i < sizeof(digest); ++i) snprintf(hex + 2*i, 3, "%02x", digest[i]);
        if (strcmp(hex, usb_digest) || prefs.putBytes("approved", digest, sizeof(digest)) != sizeof(digest))
            return false;
    } else {
        uint8_t expected[32];
        if (prefs.getBytes("approved", expected, sizeof(expected)) != sizeof(expected) ||
            memcmp(expected, digest, sizeof(expected))) return false;
    }
    UsbStorageLock lock;
    if (!lock || is_usb_mounted()) return false;
    return esp_ota_set_boot_partition(target) == ESP_OK;
}
