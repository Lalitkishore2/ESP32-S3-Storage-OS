#pragma once

bool web_server_init(const char* admin_password, bool station = false,
                     const char* user = "admin", bool directory = false);
