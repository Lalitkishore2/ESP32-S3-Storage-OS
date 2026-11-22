#pragma once
#include <cstdarg>
struct TestSerial {
    template<class... Args> void printf(const char*, Args...) {}
    void println(const char*) {}
};
extern TestSerial Serial;
#include <cstdint>
inline uint32_t esp_random() { static uint32_t next; return ++next; }
