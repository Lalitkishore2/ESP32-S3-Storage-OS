#pragma once

#include <cstddef>

bool sanitize_usb_path(const char* path, char* safePath, size_t maxLen);

bool storage_reserved_name(const char* name);
bool sanitize_storage_user_path(const char* path, char* safe, size_t size, bool root_allowed);
