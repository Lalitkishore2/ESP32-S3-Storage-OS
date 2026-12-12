#include "storage_path.h"
#include "config.h"
#include <cstring>
#include <strings.h>

bool sanitize_usb_path(const char* path, char* safePath, size_t maxLen) {
    if (!path || !safePath || !maxLen) return false;
    constexpr size_t prefix = sizeof(VFS_MOUNT_PATH) - 1;
    if (maxLen <= prefix) return false;
    memcpy(safePath, VFS_MOUNT_PATH, prefix);
    size_t length = prefix;

    while (*path) {
        if (*path == '/') {
            ++path;
            continue;
        }
        const char* start = path;
        while (*path && *path != '/') {
            const unsigned char c = *path++;
            if (c < 32 || c == 127 || strchr("\\:*?\"<>|", c)) return false;
        }
        const size_t count = path - start;
        if (start[count - 1] == '.' || start[count - 1] == ' ') return false;
        if (length + count + 1 >= maxLen) return false;
        safePath[length++] = '/';
        memcpy(safePath + length, start, count);
        length += count;
    }
    safePath[length] = 0;
    return true;
}

bool storage_reserved_name(const char* name) {
    return !strcasecmp(name, "STGHUB") || !strcasecmp(name, ".mm_cache") ||
           !strcasecmp(name, ".mm_journal") || strchr(name, '~');
}

bool sanitize_storage_user_path(const char* path, char* safe, size_t size, bool root_allowed) {
    if (!sanitize_usb_path(path, safe, size)) return false;
    const char* component = safe + sizeof(VFS_MOUNT_PATH) - 1;
    if (!*component) return root_allowed;
    for (++component; *component;) {
        const char* slash = strchr(component, '/');
        const size_t length = slash ? static_cast<size_t>(slash - component) : strlen(component);
        char name[280];
        if (length >= sizeof(name)) return false;
        memcpy(name, component, length);
        name[length] = 0;
        if (storage_reserved_name(name)) return false;
        if (!slash) break;
        component = slash + 1;
    }
    return true;
}
