#include "ntfs_reader.h"
#include "web_server.h"
#include "config.h"
#include "mm_manager.h"
#include "ota_update.h"
#include "usb_msc.h"
#include "storage_service.h"
#include <WiFi.h>
#include <esp_http_server.h>
#include <esp_timer.h>
#include <esp_system.h>
#include <esp_ota_ops.h>
#include <mbedtls/base64.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/sha256.h>
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <strings.h>
#include <dirent.h>
#include <fcntl.h>
#include <inttypes.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>
#include "dashboard.inc"
#include "project_mode.h"
#include <mutex>

namespace {
constexpr size_t max_upload = 64 * 1024 * 1024;
constexpr uint32_t max_transfer_ms = 180000;
uint8_t admin_digest[32];
char expected_host[16];
bool station_session;
bool directory_host;
char account[21];
bool public_read;
uint32_t last_failed_auth;
unsigned failed_auth;
httpd_handle_t server;
httpd_handle_t project_server;
std::mutex session_guard;

esp_err_t reply(httpd_req_t* req, const char* status, const char* body,
                const char* type = "text/plain; charset=utf-8") {
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, type);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    return httpd_resp_sendstr(req, body);
}

esp_err_t reject(httpd_req_t* req, const char* status, const char* message) {
    reply(req, status, message);
    // Close rejected requests with unread bodies.
    return ESP_FAIL;
}

// The HTTP server task serializes handlers. Sessions live only in RAM.
struct Session {
    char token[49];
    int64_t expires;
};
Session sessions[6]{};

Session* current_session(httpd_req_t* req) {
    char cookies[512];
    if (httpd_req_get_hdr_value_str(req, "Cookie", cookies, sizeof(cookies)) != ESP_OK) return nullptr;
    char* state = nullptr;
    for (char* part = strtok_r(cookies, ";", &state); part; part = strtok_r(nullptr, ";", &state)) {
        while (*part == ' ') ++part;
        if (strncmp(part, "hub_session=", 12) || strlen(part + 12) != 48) continue;
        for (auto& session : sessions) {
            if (session.expires <= esp_timer_get_time()) continue;
            unsigned diff = 0;
            for (size_t i = 0; i < 48; ++i) diff |= session.token[i] ^ part[i + 12];
            if (!diff) return &session;
        }
    }
    return nullptr;
}

bool allowed_host(httpd_req_t* req) {
    char host[40];
    char local[40];
    if (station_session) snprintf(local, sizeof(local), "%s.local", WiFi.getHostname());
    if (httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) != ESP_OK) return false;
    if (req->handle == project_server) {
        char* port = strchr(host, ':');
        if (!port || strcmp(port, ":8080")) return false;
        *port = 0;
    }
    if ((station_session ? (strcasecmp(host, local) && WiFi.localIP().toString() != host)
                         : strcmp(host, expected_host) != 0)) {
        reject(req, "403 Forbidden", "Open the device IP directly.");
        return false;
    }
    return true;
}

bool valid_request(httpd_req_t* req) {
    if (!allowed_host(req)) return false;
    if (req->method == HTTP_GET) return true;
    char token[8];
    if (httpd_req_get_hdr_value_str(req, "X-Storage-Request", token, sizeof(token)) != ESP_OK ||
        strcmp(token, "1")) {
        reject(req, "403 Forbidden", "Missing request header.");
        return false;
    }
    if (httpd_req_get_hdr_value_len(req, "Origin")) {
        char host[40], origin[52], expected[52];
        if (httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) != ESP_OK) return false;
        snprintf(expected, sizeof(expected), "http://%s", host);
        if (httpd_req_get_hdr_value_str(req, "Origin", origin, sizeof(origin)) != ESP_OK ||
            strcasecmp(origin, expected)) {
            reject(req, "403 Forbidden", "Unexpected request origin.");
            return false;
        }
    }
    return true;
}

bool authorized(httpd_req_t* req, bool login = false) {
    if (!valid_request(req)) return false;
    if (public_read) {
        if (!login && req->method == HTTP_GET) return true;
        reject(req, "403 Forbidden", "Sign-in required.");
        return false;
    }
    if (!login) {
        std::lock_guard<std::mutex> lock(session_guard);
        if (current_session(req)) return true;
    }
    if (!httpd_req_get_hdr_value_len(req, "Authorization")) {
        reject(req, "401 Unauthorized", "Please sign in.");
        return false;
    }
    const uint32_t now = millis();
    if (now - last_failed_auth >= 10000) failed_auth = 0;
    if (failed_auth >= 5) {
        reject(req, "429 Too Many Requests", "Retry after ten seconds.");
        return false;
    }
    char provided[124]{};
    const bool header_ok = httpd_req_get_hdr_value_str(req, "Authorization", provided,
                                                     sizeof(provided)) == ESP_OK;
    if (header_ok && strncasecmp(provided, "Basic ", 6) == 0) memcpy(provided, "Basic ", 6);
    uint8_t provided_digest[sizeof(admin_digest)]{};
    const int hashed = mbedtls_sha256_ret(reinterpret_cast<const unsigned char*>(provided),
                                           strlen(provided), provided_digest, 0);
    unsigned difference = 0;
    for (size_t i = 0; i < sizeof(admin_digest); ++i) difference |= provided_digest[i] ^ admin_digest[i];
    mbedtls_platform_zeroize(provided_digest, sizeof(provided_digest));
    mbedtls_platform_zeroize(provided, sizeof(provided));
    if (!header_ok || hashed != 0 || difference) {
        ++failed_auth;
        last_failed_auth = now;
        reject(req, "401 Unauthorized", "Enter the board login ID and password.");
        return false;
    }
    failed_auth = 0;
    return true;
}

esp_err_t sign_in(httpd_req_t* req) {
    if (public_read) return reject(req, "403 Forbidden", "Guest access is enabled.");
    if (!authorized(req, true)) return ESP_FAIL;
    std::lock_guard<std::mutex> lock(session_guard);
    Session* slot = current_session(req);
    if (!slot) {
        slot = sessions;
        for (auto& candidate : sessions)
            if (candidate.expires < slot->expires) slot = &candidate;
    }
    uint8_t random[24];
    esp_fill_random(random, sizeof(random));
    for (size_t i = 0; i < sizeof(random); ++i)
        snprintf(slot->token + i * 2, 3, "%02x", random[i]);
    slot->expires = esp_timer_get_time() + 8LL * 3600 * 1000000;
    char cookie[128];
    snprintf(cookie, sizeof(cookie), "hub_session=%s; HttpOnly; SameSite=Strict; Path=/", slot->token);
    httpd_resp_set_hdr(req, "Set-Cookie", cookie);
    return reply(req, "200 OK", "Signed in.");
}

esp_err_t sign_out(httpd_req_t* req) {
    if (!valid_request(req)) return ESP_FAIL;
    std::lock_guard<std::mutex> lock(session_guard);
    if (auto* slot = current_session(req)) *slot = {};
    httpd_resp_set_hdr(req, "Set-Cookie", "hub_session=; Max-Age=0; Path=/; HttpOnly; SameSite=Strict");
    return reply(req, "200 OK", "Signed out.");
}

// The directory never accepts passwords or forwards Authorization headers.
// Each destination authenticates the browser on its own origin.
esp_err_t directory_page(httpd_req_t* req) {
    char host[40];
    if (!directory_host ||
        httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) != ESP_OK ||
        (strcasecmp(host, "storage.local") && WiFi.localIP().toString() != host))
        return reject(req, "404 Not Found", "Directory unavailable.");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Referrer-Policy", "no-referrer");
    httpd_resp_set_hdr(req, "Content-Security-Policy",
        "default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; "
        "base-uri 'none'; frame-ancestors 'none'; form-action 'none'");
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    // Only lower-case DNS-label characters are permitted in account.
    const char* begin = R"DIR(<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Choose a Storage Hub</title>
<style>
*{box-sizing:border-box}
body{background:#f3f6f8;font:15px/1.5 "Segoe UI",system-ui;color:#172b39;margin:0;padding:16px}
main{max-width:420px;margin:9vh auto;background:white;padding:clamp(20px,6vw,34px);border:1px solid #dbe4e8;border-radius:16px}
input,button{display:block;font:inherit;padding:11px 13px;width:100%;margin:7px 0 18px;border:1px solid #bdcfd8;border-radius:9px}
button{background:#006c60;color:white;cursor:pointer;font-weight:600}p{font-size:14px;color:#506679}
b{display:flex;align-items:center;gap:10px;font-size:21px;letter-spacing:-.05em}
.mark{display:inline-block;width:34px;height:34px;border-radius:10px;background:#006c60;position:relative;flex:none}
.mark:before,.mark:after{content:"";position:absolute;left:7px;top:9px;width:20px;height:6px;border-radius:2px;background:radial-gradient(circle at 16px 3px,#006c60 1px,transparent 1.4px),white}
.mark:after{top:18px;background-color:#87f4ce}

h1{font-size:clamp(25px,6vw,32px);letter-spacing:-.04em;margin:28px 0 18px}label{font-weight:600}input{font-size:16px;font-weight:400}
:focus-visible{outline:3px solid #26a891;outline-offset:3px}</style>
<main><b><span class="mark" aria-hidden="true"></span>Storage OS</b><h1>Choose your board</h1><form><label>Board login ID
<input id="id" required maxlength="20" pattern="[a-z0-9]([a-z0-9\-]*[a-z0-9])?" autocomplete="username" autocapitalize="none"></label>
<button>Continue to board</button></form><p>The next screen asks for your password. Use a trusted network because HTTP is unencrypted.</p></main>
<script>document.querySelector("form").onsubmit=e=>{e.preventDefault();
const id=document.getElementById("id").value;
if(!/^[a-z0-9]([a-z0-9-]*[a-z0-9])?$/.test(id))return;
location.assign((id===")DIR";
    const char* end = R"DIR(" ? "/dashboard" : "http://storage-"+id +".local/")+"#"+id)}</script></html>)DIR";
    if (httpd_resp_sendstr_chunk(req, begin) != ESP_OK ||
        httpd_resp_sendstr_chunk(req, account) != ESP_OK ||
        httpd_resp_sendstr_chunk(req, end) != ESP_OK) return ESP_FAIL;
    return httpd_resp_send_chunk(req, nullptr, 0);
}

esp_err_t index(httpd_req_t* req) {
    if (!allowed_host(req)) return ESP_FAIL;
    httpd_resp_set_hdr(req, "Content-Security-Policy",
                      "default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; "
                      "connect-src 'self'; base-uri 'none'; frame-ancestors 'none'; form-action 'none'");
    return reply(req, "200 OK", dashboard, "text/html; charset=utf-8");
}

esp_err_t home(httpd_req_t* req) {
    char host[40];
    if (directory_host && httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) == ESP_OK &&
        !strcasecmp(host, "storage.local")) return directory_page(req);
    return index(req);
}

esp_err_t stats(httpd_req_t* req) {
    if (!authorized(req)) return ESP_FAIL;
    UsbStorageLock lock;
    const auto cache = lock ? mm_get_stats() : mm_stats_t{};
    const esp_partition_t* running = esp_ota_get_running_partition();
    const uint64_t total = lock ? get_usb_total_bytes() : 0;
    const uint64_t free = lock ? get_usb_free_bytes() : 0;
    const auto drive = lock ? usb_specs() : StorageSpecs{};
    char diagnostics[144];
    usb_diagnostics(diagnostics,sizeof(diagnostics));
    char json[1792];
    const int length = snprintf(json, sizeof(json),
             "{\"format\":\"%s\",\"manufacturer\":\"%s\",\"model\":\"%s\",\"usbId\":\"%04x:%04x\","
             "\"deviceBytes\":%" PRIu64 ",\"sectorBytes\":%u,\"clusterBytes\":%u,\"startSector\":%u,"
             "\"writeCapable\":%s,\"layout\":\"%s\",\"usbIssue\":\"%s\",\"usbDiagnostics\":\"%s\",\"generation\":%u,\"writable\":%s,\"guest\":%s,\"login\":\"%s\",\"ip\":\"%s\",\"cpuMHz\":%u,\"device\":\"%s\",\"mounted\":%s,\"readOnly\":%s,\"station\":%s,\"usbState\":\"%s\",\"capacity\":%" PRIu64 ",\"free\":%" PRIu64
             ",\"flash\":%u,\"heap\":%u,\"largestHeap\":%u,\"psram\":%u,"
             "\"freePsram\":%u,\"largestPsram\":%u,\"pages\":%u,\"dirty\":%u,"
             "\"hits\":%u,\"misses\":%u,\"resetReason\":%d,\"uptime\":%lu,\"slot\":\"%s\",\"ota\":\"%s\"}",
             drive.format ? drive.format : "Unknown", drive.manufacturer, drive.model,
             unsigned(drive.vendor), unsigned(drive.product), drive.device_bytes,
             unsigned(drive.sector_bytes), unsigned(drive.cluster_bytes), unsigned(drive.start_sector),
             drive.write_capable ? "true":"false", drive.layout, usb_issue(), diagnostics, unsigned(usb_media_generation()), lock && is_usb_mounted() && !usb_read_only() && !public_read &&
             project_can_write() ? "true" : "false",
             public_read ? "true" : "false", account, (station_session ? WiFi.localIP() : WiFi.softAPIP()).toString().c_str(),
             getCpuFrequencyMhz(), station_session ? WiFi.getHostname() : WiFi.softAPSSID().c_str(), is_usb_mounted() ? "true" : "false", lock && usb_read_only() ? "true" : "false", station_session ? "true" : "false", usb_mount_state(), total, free,
             ESP.getFlashChipSize(), ESP.getFreeHeap(), ESP.getMaxAllocHeap(),
             ESP.getPsramSize(), ESP.getFreePsram(), ESP.getMaxAllocPsram(),
             cache.used_pages, cache.dirty_pages, cache.hits, cache.misses,
             static_cast<int>(esp_reset_reason()), millis() / 1000, running ? running->label : "", ota_status());
    if (length < 0 || size_t(length) >= sizeof(json))
        return reject(req, "500 Internal Server Error", "Telemetry unavailable.");
    return reply(req, "200 OK", json, "application/json");
}

int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool request_path(httpd_req_t* req, const char* field, char (&path)[280]) {
    char query[512], encoded[512];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, field, encoded, sizeof(encoded)) != ESP_OK) return false;
    size_t length = 0;
    for (const char* c = encoded; *c; ++c) {
        if (length == sizeof(path) - 1) return false;
        if (*c == '%') {
            if (!c[1] || !c[2]) return false;
            const int upper = hex_digit(c[1]), lower = hex_digit(c[2]);
            if (upper < 0 || lower < 0 || (upper == 0 && lower == 0)) return false;
            path[length++] = (upper << 4) | lower;
            c += 2;
        } else {
            path[length++] = *c == '+' ? ' ' : *c;
        }
    }
    path[length] = 0;
    return length > 0;
}

bool user_path(httpd_req_t* req, const char* field, char (&path)[280], bool root_allowed = false) {
    char decoded[280];
    return request_path(req, field, decoded) &&
           sanitize_storage_user_path(decoded, path, sizeof(path), root_allowed);
}

esp_err_t storage_failure(httpd_req_t* req, StorageStatus status) {
    switch (status) {
        case StorageStatus::Busy:
        case StorageStatus::Unmounted:
            return reject(req, "503 Service Unavailable", "USB storage unavailable or busy.");
        case StorageStatus::NotFound:
            return reject(req, "404 Not Found", "File or folder not found.");
        case StorageStatus::InvalidPath:
            return reject(req, "400 Bad Request", "Invalid file path.");
        case StorageStatus::Exists:
            return reject(req, "409 Conflict", "Destination already exists.");
        case StorageStatus::ReadOnly:
            return reject(req, "403 Forbidden", "This volume is read-only.");
        case StorageStatus::DiskFull:
            return reject(req, "507 Insufficient Storage", "USB storage is full.");
        default:
            return reject(req, "500 Internal Server Error", "USB I/O failed.");
    }
}

esp_err_t send_entry(httpd_req_t* req, unsigned& count, const char* name, bool directory, uint64_t size) {
    if (strlen(name) >= 256) return ESP_FAIL;
    char row[256 * 6 + 96];
    char* out = row;
    if (count++) *out++ = ',';
    out += sprintf(out, "{\"name\":\"");
    for (const unsigned char* c = reinterpret_cast<const unsigned char*>(name); *c; ++c) {
        if (*c == '"' || *c == '\\') *out++ = '\\';
        if (*c < 32) out += sprintf(out, "\\u%04x", *c);
        else *out++ = *c;
    }
    sprintf(out, "\",\"directory\":%s,\"size\":%" PRIu64 "}",
            directory ? "true" : "false", size);
    return httpd_resp_sendstr_chunk(req, row);
}

esp_err_t list_files(httpd_req_t* req) {
    if (!authorized(req)) return ESP_FAIL;
    UsbStorageLock lock;
    if (!lock || !is_usb_mounted()) return reject(req, "503 Service Unavailable", "Storage unavailable.");
    char path[280];
    if (!user_path(req, "path", path, true)) return reject(req, "400 Bad Request", "Invalid path.");
    auto reader = usb_ntfs();
    DIR* dir = reader ? nullptr : opendir(path);
    if (!reader && !dir) return reject(req, "404 Not Found", "Could not open directory.");

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    // Bounded listing. Stream each row and indicate whether more entries exist.
    esp_err_t result = httpd_resp_sendstr_chunk(req, "{\"items\":[");
    unsigned count = 0;
    bool more = false;
    int read_error = 0;
    if (reader && result == ESP_OK) {
        struct Listing { httpd_req_t* req; unsigned& count; bool& more; esp_err_t& result; };
        Listing listing{req, count, more, result};
        if (!reader->list(path + sizeof(VFS_MOUNT_PATH) - 1, [](const NtfsReader::Entry& e, void* ctx) {
                auto& out = *static_cast<Listing*>(ctx);
                if (!is_usb_mounted()) return false;
                if (storage_reserved_name(e.name)) return true;
                if (out.count == 256) { out.more = true; return false; }
                out.result = send_entry(out.req, out.count, e.name, e.directory, e.size);
                return out.result == ESP_OK;
            }, &listing)) return ESP_FAIL;
    }
    while (dir && result == ESP_OK && is_usb_mounted()) {
        errno = 0;
        const dirent* ent = readdir(dir);
        if (!ent) { read_error = errno; break; }
        if (!strcmp(ent->d_name, ".") || !strcmp(ent->d_name, "..") || storage_reserved_name(ent->d_name)) continue;
        if (count == 256) { more = true; break; }
        char child[560];
        int length = snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
        struct stat st{};
        if (length < 0 || static_cast<size_t>(length) >= sizeof(child) || stat(child, &st) != 0) {
            read_error = EIO;
            break;
        }
        result = send_entry(req, count, ent->d_name, S_ISDIR(st.st_mode), st.st_size);
    }
    if ((dir && closedir(dir) != 0) || read_error || !is_usb_mounted() || result != ESP_OK) return ESP_FAIL;
    if (httpd_resp_sendstr_chunk(req, more ? "],\"truncated\":true}" : "],\"truncated\":false}") != ESP_OK) {
        return ESP_FAIL;
    }
    return httpd_resp_send_chunk(req, nullptr, 0);
}

esp_err_t download(httpd_req_t* req) {
    if (!authorized(req)) return ESP_FAIL;
    char path[280];
    if (!request_path(req, "path", path)) return reject(req, "400 Bad Request", "Invalid path.");
    StorageReader file;
    const auto opened = file.open(path);
    if (opened != StorageStatus::Ok) return storage_failure(req, opened);
    std::unique_ptr<char[]> buffer(new (std::nothrow) char[FILE_BUFFER_SIZE]);
    if (!buffer) return reject(req, "503 Service Unavailable", "Transfer buffer unavailable.");
    httpd_resp_set_hdr(req, "Content-Disposition", "attachment");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_type(req, "application/octet-stream");
    uint64_t remaining = file.size();
    const uint32_t begin = millis();
    while (remaining && millis() - begin < max_transfer_ms) {
        const size_t size = std::min<uint64_t>(FILE_BUFFER_SIZE, remaining);
        const auto read = file.read(buffer.get(), size);
        if (read.status != StorageStatus::Ok || read.bytes != size ||
            httpd_resp_send_chunk(req, buffer.get(), size) != ESP_OK) break;
        remaining -= size;
    }
    if (file.close() != StorageStatus::Ok || remaining) return ESP_FAIL;
    return httpd_resp_send_chunk(req, nullptr, 0);
}

bool same_mount(httpd_req_t* req) {
    char actual[16], expected[16];
    snprintf(expected, sizeof(expected), "%u", unsigned(usb_media_generation()));
    return is_usb_mounted() &&
        httpd_req_get_hdr_value_str(req, "X-Storage-Generation", actual, sizeof(actual)) == ESP_OK &&
        !strcmp(actual, expected);
}

esp_err_t access_mode(httpd_req_t* req) {
    if (!authorized(req)) return ESP_FAIL;
    char action[280];
    if (!request_path(req, "action", action))
        return reject(req, "400 Bad Request", "Choose a drive action.");
    UsbStorageLock lock;
    if (!lock || !same_mount(req))
        return reject(req, "409 Conflict", "Drive changed or busy. Refresh first.");
    bool ok = false;
    if (!strcmp(action, "workspace")) {
        ok = project_idle() && usb_open_workspace();
    } else if (!strcmp(action, "off")) {
        ok = project_enable_write(false);
    } else if (!strcmp(action, "on")) {
        ok = usb_specs().write_capable && project_enable_write(true);
    } else return reject(req, "400 Bad Request", "Unknown drive action.");
    if (!ok) return reject(req, "409 Conflict", !strcmp(action,"on") && *usb_issue()
        ? usb_issue() : "Access unchanged. Check drive compatibility and stop active projects.");
    return reply(req, "200 OK", "Access updated.");
}

bool writable_mount(httpd_req_t* req) {
    if (!public_read && project_can_write() && same_mount(req)) return true;
    reject(req, "403 Forbidden", "Drive changed or read-only. Refresh and enable writes.");
    return false;
}

esp_err_t upload(httpd_req_t* req) {
    if (!authorized(req)) return ESP_FAIL;
    if (req->content_len > max_upload) return reject(req, "413 Payload Too Large", "Upload exceeds 64 MiB.");
    char path[280];
    if (!request_path(req, "path", path)) return reject(req, "400 Bad Request", "Invalid path.");
    StagedStorageFile file;
    if (!writable_mount(req)) return ESP_FAIL;
    const auto opened = file.open(path);
    if (opened != StorageStatus::Ok) {
        // Drain small rejected bodies so closing the socket does not reset
        // the connection before a client can read its HTTP error.
        if (req->content_len <= 4096) {
            char discard[512];
            size_t unread = req->content_len;
            while (unread) {
                const int received = httpd_req_recv(req, discard, std::min(unread, sizeof(discard)));
                if (received <= 0) break;
                unread -= received;
            }
        }
        return storage_failure(req, opened);
    }
    std::unique_ptr<char[]> buffer(new (std::nothrow) char[FILE_BUFFER_SIZE]);
    if (!buffer) return reject(req, "503 Service Unavailable", "Transfer buffer unavailable.");
    size_t remaining = req->content_len;
    const uint32_t begin = millis();
    while (remaining && millis() - begin < max_transfer_ms) {
        const int received = httpd_req_recv(req, buffer.get(), std::min<size_t>(FILE_BUFFER_SIZE, remaining));
        if (received <= 0) break;
        const auto written = file.write(buffer.get(), received);
        if (written.status != StorageStatus::Ok) return storage_failure(req, written.status);
        remaining -= received;
    }
    if (remaining) return reject(req, "400 Bad Request", "Upload incomplete.");
    const auto committed = file.commit();
    if (committed != StorageStatus::Ok) return storage_failure(req, committed);
    return reply(req, "201 Created", "File created.");
}

bool remove_tree(const char* path, unsigned depth, unsigned& budget) {
    if (!is_usb_mounted() || depth > 8 || !budget) return false;
    --budget;
    struct stat st{};
    if (stat(path, &st) != 0) return false;
    if (!S_ISDIR(st.st_mode)) return unlink(path) == 0;
    DIR* dir = opendir(path);
    if (!dir) return false;
    bool ok = true;
    while (ok) {
        errno = 0;
        const dirent* ent = readdir(dir);
        if (!ent) { ok = errno == 0; break; }
        if (!strcmp(ent->d_name, ".") || !strcmp(ent->d_name, "..")) continue;
        if (storage_reserved_name(ent->d_name)) { ok = false; break; }
        char child[280];
        const int len = snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
        ok = len > 0 && len < static_cast<int>(sizeof(child)) && remove_tree(child, depth + 1, budget);
    }
    if (closedir(dir) != 0) ok = false;
    return ok && rmdir(path) == 0;
}

enum class Change { MakeDirectory, Delete, Move };

template<Change operation>
esp_err_t change_file(httpd_req_t* req) {
    if (!authorized(req)) return ESP_FAIL;
    if (req->content_len) return reject(req, "400 Bad Request", "Unexpected request body.");
    UsbStorageLock lock;
    if (!lock || !is_usb_mounted()) return reject(req, "503 Service Unavailable", "Storage unavailable.");
    if (!writable_mount(req)) return ESP_FAIL;
    if (usb_read_only()) return storage_failure(req, StorageStatus::ReadOnly);
    char path[280];
    if (!user_path(req, "path", path)) return reject(req, "400 Bad Request", "Invalid path.");
    bool success;
    if (operation == Change::MakeDirectory) {
        success = mkdir(path, 0700) == 0;
    } else if (operation == Change::Delete) {
        unsigned budget = 1024;
        success = remove_tree(path, 0, budget);
    } else {
        char destination[280];
        if (!user_path(req, "destination", destination)) return reject(req, "400 Bad Request", "Invalid destination.");
        struct stat st{};
        if (stat(destination, &st) == 0) return reject(req, "409 Conflict", "Destination already exists.");
        success = errno == ENOENT && rename(path, destination) == 0;
    }
    invalidate_usb_capacity();
    return success && is_usb_mounted()
        ? reply(req, "200 OK", "Done.")
        : reject(req, "500 Internal Server Error", "Operation incomplete. Refresh the directory.");
}

esp_err_t eject(httpd_req_t* req) {
    if (!authorized(req)) return ESP_FAIL;
    if (req->content_len) return reject(req, "400 Bad Request", "Unexpected request body.");
    UsbStorageLock lock;
    if (!lock || !same_mount(req)) return reject(req, "409 Conflict", "Drive changed or busy. Refresh first.");
    if (!usb_eject()) return reject(req, "503 Service Unavailable", "Could not eject.");
    return reply(req, "200 OK", "Unmounted. The drive can be removed.");
}

esp_err_t mode_info(httpd_req_t* req) {
    if (req->handle == project_server) {
        if (!allowed_host(req)) return ESP_FAIL;
        std::lock_guard<std::mutex> lock(session_guard);
        if (!current_session(req)) return reject(req, "401 Unauthorized", "Sign in on the hub.");
    } else {
        if (public_read) return reject(req, "403 Forbidden", "Dashboard login required.");
        if (!authorized(req)) return ESP_FAIL;
    }
    char json[1600];
    project_status(json, sizeof(json));
    return reply(req, "200 OK", json, "application/json");
}

esp_err_t mode_control(httpd_req_t* req) {
    if (!authorized(req)) return ESP_FAIL;
    char action[280], value[280];
    if (!request_path(req, "action", action))
        return reject(req, "400 Bad Request", "Expected a project action.");
    bool ok = false;
    if (!strcmp(action, "input")) {
        char line[121];
        if (!req->content_len || req->content_len >= sizeof(line))
            return reject(req, "400 Bad Request", "Enter 1 to 120 bytes.");
        size_t n = 0;
        while (n < req->content_len) {
            int got = httpd_req_recv(req, line+n, req->content_len-n);
            if (got <= 0) return ESP_FAIL;
            n += got;
        }
        line[n] = 0;
        if (strlen(line) != n || strpbrk(line, "\r\n") || !project_input(line))
            return reject(req, "409 Conflict", "Terminal unavailable or input queue full.");
        return reply(req, "200 OK", "Queued.");
    }
    if (req->content_len) return reject(req, "400 Bad Request", "Unexpected body.");
    if (!strcmp(action, "start")) ok = project_start(nullptr);
    else if (!strcmp(action, "profile") && request_path(req, "name", value)) ok = project_start(value);
    else if (!strcmp(action, "stop")) ok = project_stop();
    else if (!strcmp(action, "read") && request_path(req, "path", value)) ok = project_read(value);
    else if (!strcmp(action, "standalone") && standalone_select(nullptr)) {
        auto result = reply(req, "200 OK", "Restarting in standalone mode.");
        delay(400);
        ESP.restart();
        return result;
    }
    return ok ? reply(req, "200 OK", "Accepted.") :
        reject(req, "409 Conflict", "Check mode, profile and media. Eject storage before standalone launch.");
}

esp_err_t project_view(httpd_req_t* req) {
    if (!allowed_host(req)) return ESP_FAIL;
    httpd_resp_set_hdr(req, "Content-Security-Policy", "default-src 'none'; connect-src 'self'; "
        "style-src 'unsafe-inline'; script-src 'unsafe-inline'; base-uri 'none'; frame-ancestors 'none'");
    return reply(req, "200 OK", R"VIEW(<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Storage OS · Live project</title>
<style>
body{background:#f3f6f8;color:#172b39;max-width:900px;margin:5vh auto;padding:16px;font:15px/1.5 "Segoe UI",system-ui}
main{background:white;border:1px solid #dbe4e8;border-radius:16px;padding:clamp(16px,4vw,32px)}
a{color:#006c60;font-weight:600}h1{letter-spacing:-.04em;overflow-wrap:anywhere;margin-bottom:4px}
p{color:#506679;margin-top:0}pre{min-height:240px;padding:20px;border-radius:12px;font:14px/1.7 Consolas,monospace;
background:#102a39;color:#b8fadc;white-space:pre-wrap;overflow-wrap:anywhere}</style>
<main><a id="back">Storage OS dashboard</a><h1 id="name">Live project</h1>
<p id="detail" role="status">Connecting…</p><pre id="log"></pre></main>
<script>
const el=id=>document.getElementById(id);
el('back').href='http://'+location.hostname+'/dashboard';
async function poll(){
 if(document.hidden){setTimeout(poll,2000);return;}
 try{
  const r=await fetch('/api/project',{cache:'no-store'});
  if(!r.ok)throw Error('Sign in on the dashboard using this same hostname.');
  const p=await r.json();
  el('name').textContent=p.name||'Storage mode';
  el('detail').textContent=p.mode==='integrated'&&p.sketch?'Core 1 · '+p.ticks+' loops':p.mode==='integrated'?'Core 1 · GPIO '+p.pin+' · '+p.period+' ms · '+p.ticks+' samples':p.mode;
  if(el('log').textContent!==p.log)el('log').textContent=p.log;
 }catch(e){el('name').textContent='Live project';el('log').textContent='';el('detail').textContent=e.message;}
 setTimeout(poll,2000);
}poll();
</script></html>)VIEW", "text/html; charset=utf-8");
}
}

bool web_server_init(const char* admin_password, bool station, const char* user, bool directory) {
    char plain[86];
    int length = snprintf(plain, sizeof(plain), "%s:%s", user, admin_password);
    size_t encoded = 0;
    char authorization[124] = "Basic ";
    if (length <= 0 || static_cast<size_t>(length) >= sizeof(plain)) return false;
    int result = mbedtls_base64_encode(reinterpret_cast<unsigned char*>(authorization + 6),
                                       sizeof(authorization) - 6, &encoded,
                                       reinterpret_cast<const unsigned char*>(plain), length);
    mbedtls_platform_zeroize(plain, sizeof(plain));
    const int hashed = result == 0 && encoded
        ? mbedtls_sha256_ret(reinterpret_cast<const unsigned char*>(authorization),
                             encoded + 6, admin_digest, 0)
        : -1;
    mbedtls_platform_zeroize(authorization, sizeof(authorization));
    if (hashed != 0) return false;
    strlcpy(account, user, sizeof(account));
    directory_host = station && directory;
    station_session = station;
    public_read = station && !*admin_password;
    strlcpy(expected_host, (station ? WiFi.localIP() : WiFi.softAPIP()).toString().c_str(), sizeof(expected_host));

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = HTTP_PORT;
    config.stack_size = 20480;
    config.max_uri_handlers = 18;
    config.core_id = 0;
    config.max_resp_headers = 10;
    config.lru_purge_enable = true;
    config.max_open_sockets = 4;
    config.recv_wait_timeout = 5;
    config.send_wait_timeout = 5;
    if (httpd_start(&server, &config) != ESP_OK) return false;
    const httpd_uri_t routes[] = {
        {"/", HTTP_GET, home, nullptr},
        {"/dashboard", HTTP_GET, index, nullptr},
        {"/choose", HTTP_GET, directory_page, nullptr},
        {"/api/login", HTTP_POST, sign_in, nullptr},
        {"/api/logout", HTTP_POST, sign_out, nullptr},
        {"/api/project", HTTP_GET, mode_info, nullptr},
        {"/api/project", HTTP_POST, mode_control, nullptr},
        {"/api/stats", HTTP_GET, stats, nullptr},
        {"/api/access", HTTP_POST, access_mode, nullptr},
        {"/api/list", HTTP_GET, list_files, nullptr},
        {"/api/download", HTTP_GET, download, nullptr},
        {"/api/upload", HTTP_PUT, upload, nullptr},
        {"/api/mkdir", HTTP_POST, change_file<Change::MakeDirectory>, nullptr},
        {"/api/delete", HTTP_POST, change_file<Change::Delete>, nullptr},
        {"/api/move", HTTP_POST, change_file<Change::Move>, nullptr},
        {"/api/eject", HTTP_POST, eject, nullptr},
        {"/api/firmware", HTTP_PUT, [](httpd_req_t* req) {
            return authorized(req) ? ota_install(req) : ESP_FAIL;
        }, nullptr},
        {"/api/firmware/boot", HTTP_POST, [](httpd_req_t* req) {
            return authorized(req) ? ota_boot(req) : ESP_FAIL;
        }, nullptr},
    };
    for (const auto& route : routes) {
        if (station && !strncmp(route.uri, "/api/firmware", 13)) continue;
        if (!ota_updates_enabled() && !strncmp(route.uri, "/api/firmware", 13)) continue;
        if (httpd_register_uri_handler(server, &route) != ESP_OK) {
            httpd_stop(server);
            server = nullptr;
            return false;
        }
    }
    if (!public_read) {
        config.server_port = 8080;
        ++config.ctrl_port;
        config.max_open_sockets = 2;
        config.max_uri_handlers = 2;
        config.stack_size = 8192;
        const httpd_uri_t view{"/", HTTP_GET, project_view, nullptr};
        const httpd_uri_t info{"/api/project", HTTP_GET, mode_info, nullptr};
        if (httpd_start(&project_server, &config) != ESP_OK ||
            httpd_register_uri_handler(project_server, &view) != ESP_OK ||
            httpd_register_uri_handler(project_server, &info) != ESP_OK) {
            if (project_server) httpd_stop(project_server);
            project_server = nullptr;
            Serial.println("[APP] Project view unavailable. Use the main dashboard.");
        }
    }
    return true;
}
