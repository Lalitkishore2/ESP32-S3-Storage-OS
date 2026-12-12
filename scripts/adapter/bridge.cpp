#include "hub_serial.h"
#include "hub_identity.h"

HubSerialStream hub_serial;
void hub_sketch_setup();
void hub_sketch_loop();

const char* integrated_name() { return HUB_PROJECT_NAME; }
bool integrated_input(const char* line) { return hub_serial.enqueue(line); }
bool integrated_begin(unsigned) {
    project_log("STORAGE_OS_INTEGRATED_V1:" HUB_PROJECT_NAME);
    if (!hub_serial.start()) return false;
    hub_sketch_setup();
    hub_serial.flush();
    return true;
}
void integrated_tick(unsigned) {
    hub_sketch_loop();
    hub_serial.flush();
}
void integrated_end() { hub_serial.end(); }
