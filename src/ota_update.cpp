#include "ota_update.h"
#include "usb_msc.h"
#include <Arduino.h>
#include <atomic>
#include <esp_app_format.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <mbedtls/base64.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include <cstring>
#include <memory>

// A deployment may supply only the public key in this ignored header.
#if __has_include("ota_trust.h")
#include "ota_trust.h"
#else
static const char ota_public_key_pem[] = "";
#endif

namespace {
enum class State { Idle, Receiving, Verifying, Installing, Ready, AwaitingHealth, Committed, Failed };
std::atomic<State> state{State::Idle};
// Installation and activation run on the same HTTP server task.
const esp_partition_t* staged_partition;

esp_err_t fail(httpd_req_t* request, const char* status, const char* message) {
    state.store(State::Failed);
    httpd_resp_set_status(request, status);
    httpd_resp_set_type(request, "text/plain; charset=utf-8");
    httpd_resp_sendstr(request, message);
    return ESP_FAIL;
}

bool verify_signature(const uint8_t* image, size_t size, const char* signature) {
    uint8_t der[80];
    size_t der_size = 0;
    if (mbedtls_base64_decode(der, sizeof(der), &der_size,
                              reinterpret_cast<const unsigned char*>(signature),
                              strlen(signature)) != 0 || !der_size) return false;
    uint8_t digest[32];
    if (mbedtls_sha256_ret(image, size, digest, 0) != 0) return false;
    mbedtls_pk_context key;
    mbedtls_pk_init(&key);
    const bool verified = mbedtls_pk_parse_public_key(
        &key, reinterpret_cast<const unsigned char*>(ota_public_key_pem),
        sizeof(ota_public_key_pem)) == 0 &&
        mbedtls_pk_can_do(&key, MBEDTLS_PK_ECDSA) &&
        mbedtls_pk_get_bitlen(&key) == 256 &&
        mbedtls_pk_verify(&key, MBEDTLS_MD_SHA256, digest, sizeof(digest), der, der_size) == 0;
    mbedtls_pk_free(&key);
    return verified;
}

bool is_ota_slot(const esp_partition_t* part) {
    return part && part->type == ESP_PARTITION_TYPE_APP &&
        (part->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0 || part->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_1);
}
}

bool ota_updates_enabled() { return sizeof(ota_public_key_pem) > 1; }

const char* ota_status() {
    switch (state.load()) {
        case State::Idle: return ota_updates_enabled() ? "idle" : "disabled";
        case State::Receiving: return "receiving";
        case State::Verifying: return "verifying";
        case State::Installing: return "installing";
        case State::Ready: return "ready_to_boot";
        case State::AwaitingHealth: return "health_check";
        case State::Committed: return "committed";
        case State::Failed: return "failed";
    }
    return "failed";
}

esp_err_t ota_install(httpd_req_t* request) {
    const auto* running = esp_ota_get_running_partition();
    const auto* boot = esp_ota_get_boot_partition();
    if (!ota_updates_enabled() || !is_ota_slot(running) || !boot || boot->address != running->address) {
        return fail(request, "503 Service Unavailable", "Firmware installation unavailable.");
    }
    if (staged_partition) {
        httpd_resp_set_status(request, "409 Conflict");
        httpd_resp_sendstr(request, "An image is staged. Activate it or restart before installing another.");
        return ESP_FAIL;
    }
    const auto subtype = running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0
        ? ESP_PARTITION_SUBTYPE_APP_OTA_1 : ESP_PARTITION_SUBTYPE_APP_OTA_0;
    const auto* target = esp_partition_find_first(ESP_PARTITION_TYPE_APP, subtype, nullptr);
    if (!target || target->address == running->address) {
        return fail(request, "503 Service Unavailable", "Inactive OTA slot unavailable.");
    }
    const size_t size = request->content_len;
    if (size < sizeof(esp_image_header_t) || size > target->size) {
        return fail(request, "400 Bad Request", "Invalid image length for the OTA slot.");
    }
    char signature[112];
    if (httpd_req_get_hdr_value_str(request, "X-Firmware-Signature", signature, sizeof(signature)) != ESP_OK) {
        return fail(request, "400 Bad Request", "Missing firmware signature.");
    }
    std::unique_ptr<uint8_t, decltype(&heap_caps_free)> image(
        static_cast<uint8_t*>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)), heap_caps_free);
    if (!image) return fail(request, "503 Service Unavailable", "Insufficient contiguous PSRAM.");

    uint8_t* const image_bytes = image.get();
    state.store(State::Receiving);
    size_t offset = 0;
    const uint32_t start = millis();
    while (offset < size && millis() - start < 120000) {
        const size_t chunk = size - offset < 16384 ? size - offset : 16384;
        const int received = httpd_req_recv(request, reinterpret_cast<char*>(image_bytes + offset), chunk);
        if (received <= 0) break;
        offset += received;
    }
    if (offset != size) return fail(request, "400 Bad Request", "Incomplete firmware upload.");
    esp_image_header_t header{};
    memcpy(&header, image.get(), sizeof(header));
    if (header.magic != ESP_IMAGE_HEADER_MAGIC || header.chip_id != ESP_CHIP_ID_ESP32S3) {
        return fail(request, "400 Bad Request", "Expected an ESP32-S3 application image.");
    }
    state.store(State::Verifying);
    if (!verify_signature(image.get(), size, signature)) {
        return fail(request, "403 Forbidden", "Firmware signature verification failed.");
    }

    constexpr size_t flash_chunk_size = 4096;
    std::unique_ptr<uint8_t, decltype(&heap_caps_free)> flash_chunk(
        static_cast<uint8_t*>(heap_caps_malloc(flash_chunk_size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
        heap_caps_free);
    if (!flash_chunk) return fail(request, "503 Service Unavailable", "Flash buffer unavailable.");
    state.store(State::Installing);
    esp_ota_handle_t handle = 0;
    esp_err_t err = esp_ota_begin(target, size, &handle);
    if (err != ESP_OK) {
        Serial.printf("[OTA] Begin failed: %s\n", esp_err_to_name(err));
        return fail(request, "500 Internal Server Error", "Could not begin OTA.");
    }
    for (offset = 0; offset < size;) {
        const size_t chunk = size - offset < flash_chunk_size ? size - offset : flash_chunk_size;
        memcpy(flash_chunk.get(), image_bytes + offset, chunk);
        err = esp_ota_write(handle, flash_chunk.get(), chunk);
        if (err != ESP_OK) break;
        offset += chunk;
        if (offset % (64 * 1024) == 0) delay(1);
    }
    if (err != ESP_OK) {
        Serial.printf("[OTA] Write failed: %s\n", esp_err_to_name(err));
        const auto cleanup = esp_ota_abort(handle);
        if (cleanup != ESP_OK) Serial.printf("[OTA] Abort failed: %s\n", esp_err_to_name(cleanup));
        return fail(request, "500 Internal Server Error", "Firmware write failed.");
    }
    err = esp_ota_end(handle);
    if (err != ESP_OK) {
        Serial.printf("[OTA] ESP image validation failed: %s\n", esp_err_to_name(err));
        return fail(request, "400 Bad Request", "ESP application image validation failed.");
    }
    staged_partition = target;
    state.store(State::Ready);
    httpd_resp_set_status(request, "201 Created");
    httpd_resp_set_type(request, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(request, "Verified firmware staged. Activate it to reboot.");
}

esp_err_t ota_boot(httpd_req_t* request) {
    if (!staged_partition || request->content_len) {
        httpd_resp_set_status(request, "409 Conflict");
        httpd_resp_sendstr(request, "No activation available for this request.");
        return ESP_FAIL;
    }
    UsbStorageLock lock;
    if (!lock || (is_usb_mounted() && !usb_eject())) {
        httpd_resp_set_status(request, "503 Service Unavailable");
        return httpd_resp_sendstr(request, "Storage could not be ejected. Retry activation.");
    }
    const esp_err_t err = esp_ota_set_boot_partition(staged_partition);
    if (err != ESP_OK) {
        Serial.printf("[OTA] Boot selection failed: %s\n", esp_err_to_name(err));
        return fail(request, "500 Internal Server Error", "Could not select boot partition.");
    }
    staged_partition = nullptr;
    const auto sent = httpd_resp_sendstr(request, "Boot slot selected. Rebooting.");
    if (sent != ESP_OK) Serial.printf("[OTA] Activation reply failed: %s\n", esp_err_to_name(sent));
    delay(100);
    ESP.restart();
    return ESP_OK;
}

void ota_confirm_boot(bool healthy) {
    const auto* running = esp_ota_get_running_partition();
    esp_ota_img_states_t image_state{};
    if (!is_ota_slot(running) || esp_ota_get_state_partition(running, &image_state) != ESP_OK ||
        image_state != ESP_OTA_IMG_PENDING_VERIFY) return;
    state.store(State::AwaitingHealth);
    if (healthy) {
        const auto result = esp_ota_mark_app_valid_cancel_rollback();
        if (result == ESP_OK) {
            state.store(State::Committed);
            return;
        }
        Serial.printf("[OTA] Could not confirm running image: %s\n", esp_err_to_name(result));
    }
    state.store(State::Failed);
    if (esp_ota_check_rollback_is_possible()) {
        const auto result = esp_ota_mark_app_invalid_rollback_and_reboot();
        Serial.printf("[OTA] Rollback failed: %s\n", esp_err_to_name(result));
    } else {
        Serial.println("[OTA] No valid rollback image. Use ROM/UART recovery if needed.");
    }
}
