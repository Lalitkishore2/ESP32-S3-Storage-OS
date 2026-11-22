#ifndef CONFIG_H
#define CONFIG_H


// =========================================================================
// 1. WI-FI & NETWORK CONFIGURATION
// =========================================================================

// Wi-Fi IP Mode (true = Static IP, false = DHCP with dynamic Hostname)

#define AP_CHANNEL      1

#define HTTP_PORT       80

// =========================================================================
// 2. USB MASS STORAGE CLASS (MSC) CONFIGURATION
// =========================================================================
#ifndef VFS_MOUNT_PATH
#define VFS_MOUNT_PATH  "/usb"
#endif
#define MAX_OPEN_FILES  8

// =========================================================================
// 3. BUFFER CONFIGURATIONS
// =========================================================================
#define FILE_BUFFER_SIZE (16 * 1024) // 16KB transfer buffer

// =========================================================================
// 4. MULTI-LEVEL MEMORY MANAGER (MMManager) CONFIGURATION
// =========================================================================

// Page cache settings
#define MM_PAGE_SIZE          4096                 // 4 KiB logical pages
#define MM_CACHE_PAGES        512                  // 512 pages × 4 KB = 2 MB PSRAM cache area

// Cache directory on USB pendrive
#define MM_CACHE_DIR          VFS_MOUNT_PATH "/.mm_cache"     // Hidden directory for page cache files
#define MM_JOURNAL_PATH       VFS_MOUNT_PATH "/.mm_journal"   // Write-Ahead Log for crash recovery

// Flush & maintenance intervals
#define MM_FLUSH_INTERVAL_MS  5000                 // Background flush dirty pages every 5 seconds
#define MM_STATS_INTERVAL_MS  30000                // Print stats to serial every 30 seconds

// Observability log level (0=off, 1=errors, 2=info, 3=verbose/debug)
#define MM_DEBUG_LOG_LEVEL    2

// SLRU configuration
#define MM_SLRU_PROTECTED_RATIO  0.6f              // 60% of cache pages in protected segment
#define MM_SLRU_PROBATION_RATIO  0.4f              // 40% in probationary segment

#endif // CONFIG_H
