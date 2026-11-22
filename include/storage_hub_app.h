#pragma once

#include "storage_service.h"

// Standalone applications use these helpers from their own setup() and loop().
namespace StorageHubApp {
bool begin();
void poll();
bool eject();
}
