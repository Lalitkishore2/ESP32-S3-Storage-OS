#ifndef MM_IO_H
#define MM_IO_H

#include "mm_page_table.h"

// Called with the USB storage lock and, for cache buffers, the cache mutex.
bool mm_io_read_page(mm_page_id_t page_id, uint8_t* buffer);
bool mm_io_write_page(mm_page_id_t page_id, const uint8_t* buffer);
uint32_t mm_io_flush_dirty(PageTable* page_table, uint8_t* psram_cache);

#endif
