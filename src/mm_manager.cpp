#include <Arduino.h>
#include "mm_manager.h"
#include "mm_page_table.h"
#include "mm_io.h"
#include "usb_msc.h"
#include "esp_heap_caps.h"
#include "esp_rom_crc.h"
#include <cstring>
#include <cstdio>
#include <sys/stat.h>

// =========================================================================
// Internal State
// =========================================================================

static bool         s_mm_initialized = false;

// PSRAM page cache buffer (contiguous 2 MB block)
static uint8_t*     s_psram_cache    = nullptr;

// Page table (SLRU cache engine)
static PageTable    s_page_table;

// Statistics counters
static mm_stats_t   s_stats;

// Mounted-media generation
static uint32_t s_cache_generation;

// Mutex for thread-safe page table access
static SemaphoreHandle_t s_mm_mutex = NULL;

// =========================================================================
// Internal Helpers
// =========================================================================

static void mm_log(int level, const char* fmt, ...) {
    if (level > MM_DEBUG_LOG_LEVEL) return;
    char buf[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    Serial.printf("[MM] %s\n", buf);
}

/**
 * @brief Compute CRC32 for a data buffer using ESP32 hardware-accelerated ROM.
 */
static uint32_t mm_crc32(const uint8_t* data, size_t len) {
    return esp_rom_crc32_le(0, data, len);
}

/**
 * @brief Reset page metadata when the mounted media changes.
 */
static void refresh_cache_generation() {
    const uint32_t generation = usb_media_generation();
    if (generation == s_cache_generation) return;
    if (s_page_table.dirty_count()) {
        mm_log(1, "Discarded %u dirty pages from previous media", s_page_table.dirty_count());
    }
    s_page_table.init();
    s_cache_generation = generation;
}

/**
 * @brief Evict a page to make room for a new one.
 * 
 * If the victim is dirty, writes it back to USB first.
 * Returns the slot index of the freed entry.
 */
static mm_page_entry_t* mm_evict_one() {
    mm_page_id_t victim_id = s_page_table.evict_candidate();
    if (victim_id == MM_INVALID_PAGE_ID) {
        mm_log(1, "ERROR: Cannot evict — all pages pinned");
        return nullptr;
    }

    mm_page_entry_t* victim = s_page_table.lookup(victim_id);
    if (!victim) return nullptr;

    // If dirty, write back to USB before evicting
    if (victim->dirty) {
        uint8_t* page_data = s_psram_cache + victim->psram_offset;
        mm_log(2, "Evicting dirty page %u — writing back to USB", victim_id);

        if (!mm_io_write_page(victim_id, page_data)) return nullptr;
        s_stats.usb_writes++;
        s_stats.flushes++;
    }

    mm_log(3, "Evicted page %u (%s segment, access=%u)",
           victim_id,
           victim->slru_segment == MM_SLRU_PROTECTED ? "protected" : "probation",
           victim->access_count);

    // Remember the psram_offset before removing
    uint32_t freed_offset = victim->psram_offset;
    s_page_table.remove(victim_id);
    s_stats.evictions++;

    // Return the entry (now free, but psram_offset is preserved)
    // Find the entry that was just freed
    for (int i = 0; i < MM_CACHE_PAGES; i++) {
        mm_page_entry_t* e = s_page_table.entry_at(i);
        if (!e->valid && e->psram_offset == freed_offset) {
            return e;
        }
    }
    return nullptr;
}

// =========================================================================
// Public API Implementation
// =========================================================================

bool mm_init() {
    if (s_mm_initialized) {
        mm_log(1, "Already initialized, skipping");
        return true;
    }

    mm_log(2, "=== Multi-Level Memory Manager Initializing ===");

    // --- Step 1: Report PSRAM availability ---
    size_t psram_total = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    size_t psram_free  = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t sram_free   = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);

    mm_log(2, "PSRAM: %u KB total, %u KB free", psram_total / 1024, psram_free / 1024);
    mm_log(2, "SRAM:  %u KB free", sram_free / 1024);

    if (psram_total == 0) {
        mm_log(1, "ERROR: No PSRAM detected! Memory manager requires PSRAM.");
        mm_log(1, "Check platformio.ini: board_build.arduino.memory_type = qio_opi");
        return false;
    }

    // --- Step 2: Create thread-safety mutex ---
    s_mm_mutex = xSemaphoreCreateMutex();
    if (!s_mm_mutex) {
        mm_log(1, "ERROR: Failed to create mutex");
        return false;
    }

    // --- Step 4: Allocate PSRAM page cache ---
    size_t cache_size = (size_t)MM_CACHE_PAGES * MM_PAGE_SIZE;
    s_psram_cache = (uint8_t*)heap_caps_malloc(cache_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_psram_cache) {
        mm_log(1, "ERROR: Failed to allocate %u KB PSRAM cache", cache_size / 1024);
        vSemaphoreDelete(s_mm_mutex);
        s_mm_mutex = nullptr;
        return false;
    }
    memset(s_psram_cache, 0, cache_size);
    mm_log(2, "PSRAM cache allocated: %u KB (%d pages × %d B) at %p",
           cache_size / 1024, MM_CACHE_PAGES, MM_PAGE_SIZE, s_psram_cache);

    // --- Step 5: Initialize page table (SLRU engine) ---
    s_page_table.init();

    // --- Step 8: Initialize statistics ---
    memset(&s_stats, 0, sizeof(s_stats));
    s_stats.total_pages = MM_CACHE_PAGES;
    s_stats.psram_total = psram_total;
    s_stats.psram_free  = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    s_cache_generation = usb_media_generation();

    s_mm_initialized = true;

    mm_log(2, "=== Memory Manager Ready ===");
    return true;
}

void mm_shutdown() {
    // Resources are firmware-lifetime objects. A failed flush leaves dirty
    // entries available for retry while the same drive remains mounted.
    if (s_mm_initialized && !mm_flush_all()) mm_log(1, "Shutdown flush failed");
}

void* mm_alloc(size_t size, mm_alloc_hint_t hint) {
    if (size == 0 || hint.preferred_tier == MM_TIER_USB) return nullptr;
    const uint32_t capability = hint.preferred_tier == MM_TIER_SRAM
        ? MALLOC_CAP_INTERNAL : MALLOC_CAP_SPIRAM;
    if (!hint.alignment) return heap_caps_malloc(size, capability | MALLOC_CAP_8BIT);
    if (hint.alignment < sizeof(void*) || (hint.alignment & (hint.alignment - 1))) return nullptr;
    return heap_caps_aligned_alloc(hint.alignment, size, capability | MALLOC_CAP_8BIT);
}

void mm_free(void* ptr) {
    heap_caps_free(ptr);
}

bool mm_pin(void*) { return false; }
bool mm_unpin(void*) { return false; }

// =========================================================================
// Page I/O — serialized through the USB storage lock
// =========================================================================

size_t mm_read(mm_page_id_t id, void* buf, size_t len) {
    if (!s_mm_initialized || !buf || len == 0 || id == MM_INVALID_PAGE_ID) return 0;
    UsbStorageLock storage;
    if (!storage || !is_usb_mounted() || usb_read_only()) return 0;
    if (len > MM_PAGE_SIZE) len = MM_PAGE_SIZE;

    if (xSemaphoreTake(s_mm_mutex, pdMS_TO_TICKS(1000)) != pdTRUE) {
        mm_log(1, "ERROR: Mutex timeout on read page %u", id);
        return 0;
    }

    refresh_cache_generation();
    // Cache lookup
    mm_page_entry_t* entry = s_page_table.lookup(id);

    if (entry) {
        // === CACHE HIT ===
        s_stats.hits++;
        s_page_table.mark_accessed(id);

        uint8_t* page_data = s_psram_cache + entry->psram_offset;

        // CRC32 verification
        uint32_t computed_crc = mm_crc32(page_data, MM_PAGE_SIZE);
        if (computed_crc != entry->crc32) {
            mm_log(1, "WARNING: CRC mismatch page %u (expected: 0x%08X, got: 0x%08X)",
                   id, entry->crc32, computed_crc);
            s_stats.crc_mismatches++;
            xSemaphoreGive(s_mm_mutex);
            return 0;
        }

        memcpy(buf, page_data, len);
        xSemaphoreGive(s_mm_mutex);

        mm_log(3, "mm_page_hit: page=%u tier=PSRAM", id);
        return len;
    }

    // === CACHE MISS — load from USB ===
    s_stats.misses++;
    mm_log(3, "mm_page_miss: page=%u, loading from USB", id);

    // Find or create a cache slot
    mm_page_entry_t* slot = s_page_table.insert(id, MM_TIER_PSRAM);
    if (!slot) {
        // Cache full — evict someone
        mm_log(3, "Cache full, evicting for page %u", id);
        slot = mm_evict_one();
        if (!slot) {
            xSemaphoreGive(s_mm_mutex);
            mm_log(1, "ERROR: Cannot allocate slot for page %u", id);
            return 0;
        }
        // Now insert into the freed slot
        slot = s_page_table.insert(id, MM_TIER_PSRAM);
        if (!slot) {
            xSemaphoreGive(s_mm_mutex);
            return 0;
        }
    }

    uint8_t* page_data = s_psram_cache + slot->psram_offset;

    if (!mm_io_read_page(id, page_data)) {
        s_page_table.remove(id);
        xSemaphoreGive(s_mm_mutex);
        return 0;
    }

    s_stats.usb_reads++;
    slot->crc32 = mm_crc32(page_data, MM_PAGE_SIZE);
    memcpy(buf, page_data, len);
    xSemaphoreGive(s_mm_mutex);
    return len;
}

size_t mm_write(mm_page_id_t id, const void* buf, size_t len) {
    if (!s_mm_initialized || !buf || len == 0 || id == MM_INVALID_PAGE_ID) return 0;
    UsbStorageLock storage;
    if (!storage || !is_usb_mounted() || usb_read_only()) return 0;
    if (len > MM_PAGE_SIZE) len = MM_PAGE_SIZE;

    if (xSemaphoreTake(s_mm_mutex, pdMS_TO_TICKS(1000)) != pdTRUE) {
        mm_log(1, "ERROR: Mutex timeout on write page %u", id);
        return 0;
    }

    refresh_cache_generation();
    // Find or create cache entry
    mm_page_entry_t* entry = s_page_table.lookup(id);

    if (!entry) {
        // New page — insert into cache
        entry = s_page_table.insert(id, MM_TIER_PSRAM);
        if (!entry) {
            // Cache full — evict
            mm_page_entry_t* freed = mm_evict_one();
            if (!freed) {
                xSemaphoreGive(s_mm_mutex);
                mm_log(1, "ERROR: Cannot allocate slot for write page %u", id);
                return 0;
            }
            entry = s_page_table.insert(id, MM_TIER_PSRAM);
            if (!entry) {
                xSemaphoreGive(s_mm_mutex);
                return 0;
            }
        }
    }

    // Write data to PSRAM cache (write-back: NO immediate USB write)
    uint8_t* page_data = s_psram_cache + entry->psram_offset;
    memcpy(page_data, buf, len);
    if (len < MM_PAGE_SIZE) {
        memset(page_data + len, 0, MM_PAGE_SIZE - len);  // Zero-fill remainder
    }

    // Update metadata
    s_page_table.mark_dirty(id);
    entry->crc32 = mm_crc32(page_data, MM_PAGE_SIZE);

    s_stats.used_pages  = s_page_table.used_count();
    s_stats.dirty_pages = s_page_table.dirty_count();

    xSemaphoreGive(s_mm_mutex);

    mm_log(3, "mm_write: page=%u len=%u (dirty, write-back deferred)", id, len);
    return len;
}

// =========================================================================
// Flush
// =========================================================================

bool mm_flush(mm_page_id_t id) {
    if (!s_mm_initialized || id == MM_INVALID_PAGE_ID) return false;
    UsbStorageLock storage;
    if (!storage || !is_usb_mounted() || usb_read_only()) return false;
    if (xSemaphoreTake(s_mm_mutex, pdMS_TO_TICKS(1000)) != pdTRUE) return false;
    refresh_cache_generation();
    auto* entry = s_page_table.lookup(id);
    bool success = entry != nullptr;
    if (entry && entry->dirty) {
        success = mm_io_write_page(id, s_psram_cache + entry->psram_offset);
        if (success) {
            s_page_table.mark_clean(id);
            s_stats.flushes++;
            s_stats.usb_writes++;
        }
    }
    xSemaphoreGive(s_mm_mutex);
    return success;
}

bool mm_flush_all() {
    if (!s_mm_initialized) return false;
    UsbStorageLock storage;
    if (!storage || !is_usb_mounted() || usb_read_only()) return false;

    if (xSemaphoreTake(s_mm_mutex, pdMS_TO_TICKS(2000)) != pdTRUE) return false;

    refresh_cache_generation();
    uint32_t dirty = s_page_table.dirty_count();
    if (dirty == 0) {
        xSemaphoreGive(s_mm_mutex);
        return true;
    }

    mm_log(2, "Flush all: %u dirty pages", dirty);
    uint32_t flushed = mm_io_flush_dirty(&s_page_table, s_psram_cache);
    s_stats.flushes += flushed;
    s_stats.usb_writes += flushed;
    s_stats.dirty_pages = s_page_table.dirty_count();

    xSemaphoreGive(s_mm_mutex);
    return flushed == dirty && is_usb_mounted();
}

// =========================================================================
// Observability
// =========================================================================

mm_stats_t mm_get_stats() {
    if (!s_mm_initialized) return {};
    if (xSemaphoreTake(s_mm_mutex, pdMS_TO_TICKS(100)) != pdTRUE) return {};
    mm_stats_t stats = s_stats;
    if (is_usb_mounted() && s_cache_generation == usb_media_generation()) {
        stats.used_pages = s_page_table.used_count();
        stats.dirty_pages = s_page_table.dirty_count();
        stats.pinned_pages = s_page_table.pinned_count();
    } else {
        stats.used_pages = stats.dirty_pages = stats.pinned_pages = 0;
    }
    stats.psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    stats.sram_pool_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    xSemaphoreGive(s_mm_mutex);
    return stats;
}

void mm_print_stats() {
    if (!s_mm_initialized) {
        Serial.println("[MM] Not initialized");
        return;
    }

    mm_stats_t st = mm_get_stats();
    uint32_t total_accesses = st.hits + st.misses;
    float hit_rate = total_accesses > 0 ? (100.0f * st.hits / total_accesses) : 0.0f;

    Serial.println("[MM] ═══════════ Memory Manager Stats ═══════════");
    Serial.printf("[MM] Cache: %u/%u pages used | %u dirty | %u pinned\n",
                  st.used_pages, st.total_pages, st.dirty_pages, st.pinned_pages);
    Serial.printf("[MM] Performance: %u hits, %u misses (%.1f%% hit rate)\n",
                  st.hits, st.misses, hit_rate);
    Serial.printf("[MM] Evictions: %u | Promotions: %u | Flushes: %u\n",
                  st.evictions, st.promotions, st.flushes);
    Serial.printf("[MM] USB I/O: %u reads, %u writes\n",
                  st.usb_reads, st.usb_writes);
    Serial.printf("[MM] Integrity: %u CRC mismatches | %u journal replays\n",
                  st.crc_mismatches, st.journal_replays);
    Serial.printf("[MM] Internal heap: %u KiB free\n", st.sram_pool_free / 1024);
    Serial.printf("[MM] PSRAM: %u/%u KB free\n",
                  st.psram_free / 1024, st.psram_total / 1024);
    Serial.println("[MM] ═══════════════════════════════════════════");
}

bool mm_is_ready() {
    return s_mm_initialized;
}
