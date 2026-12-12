#pragma once
#include "volume.h"
#ifdef __cplusplus
extern "C" {
#endif
bool nt_volume_begin(uint32_t count,volume_io io);
bool nt_volume_end(void);
#ifdef __cplusplus
}
#endif
