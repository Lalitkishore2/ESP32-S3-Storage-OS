#pragma once

#include <esp_http_server.h>

bool ota_updates_enabled();
esp_err_t ota_install(httpd_req_t* request);
esp_err_t ota_boot(httpd_req_t* request);
void ota_confirm_boot(bool healthy);
const char* ota_status();
