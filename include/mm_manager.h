#pragma once

#include "mm_types.h"
#include "config.h"

// Initialize once from the application setup task. USB may be absent at boot.
bool mm_init();
bool mm_is_ready();

// Flush before shutdown. Cache resources have firmware lifetime.
void mm_shutdown();

// Allocate directly addressable memory in SRAM or PSRAM. Caller owns the pointer.
// USB is accessible through page I/O. The legacy pointer pin calls report unsupported.
void* mm_alloc(size_t size, mm_alloc_hint_t hint = {MM_TIER_PSRAM, false, 0});
void mm_free(void* ptr);
bool mm_pin(void* ptr);
bool mm_unpin(void* ptr);

// Page IDs are stable names assigned by the caller. Operations are synchronous.
// Writes update a whole logical page, zero-fill a short input and defer persistence.
// Return the transferred byte count, or zero on failure.
size_t mm_read(mm_page_id_t id, void* buf, size_t len);
size_t mm_write(mm_page_id_t id, const void* buf, size_t len);
bool mm_flush(mm_page_id_t id);
bool mm_flush_all();
mm_stats_t mm_get_stats();
void mm_print_stats();
