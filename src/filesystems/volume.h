#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef bool (*volume_io)(bool write, void* buf, uint32_t offset, uint32_t sectors);
bool volume_begin(bool ext, bool rw, uint32_t sectors, volume_io fn);
bool volume_end(void);
bool volume_stats(uint64_t* total, uint64_t* available);
#ifdef __cplusplus
}
#endif
