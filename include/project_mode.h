#pragma once
#include <cstddef>
#include <cstdint>

// Override these three weak functions in src/ for a cooperative project.
// Callbacks run on core 1. Keep each bounded and close storage handles before returning.
bool integrated_begin(unsigned pin);
void integrated_tick(unsigned pin);
void integrated_end();
void project_log(const char* message);

void project_init();
bool project_start(const char* profile);
bool project_stop();
bool project_read(const char* path);
bool project_idle();
void project_status(char* out, size_t length);
bool project_enable_write(bool enable);
bool project_can_write();
bool standalone_available();
bool standalone_select(const char* usb_digest);

// Optional adapter supplied by the PlatformIO importer.
const char* integrated_name();
bool integrated_input(const char* line);
bool project_input(const char* line);
