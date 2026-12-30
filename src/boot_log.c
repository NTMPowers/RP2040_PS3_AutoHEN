// Keeps the USB events of the last boots in the last 64 KB of flash.
// Each boot uses one 4 KB sector: 256 records of 16 bytes, newest boot number wins.
// The sector is erased before USB starts, so only short page writes happen later.
#include "app.h"
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"

#define LOG_SECTORS     (BOOT_LOG_SIZE / FLASH_SECTOR_SIZE)
#define LOG_FLASH_START (PICO_FLASH_SIZE_BYTES - LOG_SECTORS * FLASH_SECTOR_SIZE)
#define LOG_MAGIC       0xA7
#define FLUSH_DELAY_MS  100

typedef struct {
    uint32_t ms;
    uint8_t  magic;
    uint8_t  type;
    uint8_t  a;
    uint8_t  reserved;
    uint16_t b;
    uint16_t reserved2;
    uint32_t c;
} log_record_t;
_Static_assert(sizeof(log_record_t) == 16, "log record must be 16 bytes");

#define RECORDS_PER_PAGE (FLASH_PAGE_SIZE / sizeof(log_record_t))
#define PAGES            (FLASH_SECTOR_SIZE / FLASH_PAGE_SIZE)

static log_record_t page[RECORDS_PER_PAGE];
static uint32_t log_offset;
static uint32_t page_index;
static uint32_t used;
static bool dirty;
static uint32_t dirty_since;

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

const uint8_t* boot_log_data(void) { return (const uint8_t*)(XIP_BASE + LOG_FLASH_START); }

static void flush(void) {
    if (!dirty) return;
    // Unused records are 0xFF, so the same page can be programmed again later
    uint32_t irq = save_and_disable_interrupts();
    flash_range_program(log_offset + page_index * FLASH_PAGE_SIZE, (const uint8_t*)page, FLASH_PAGE_SIZE);
    restore_interrupts(irq);
    dirty = false;
}

void boot_log_init(void) {
    uint32_t newest = 0, slot = 0;
    for (uint32_t i = 0; i < LOG_SECTORS; i++) {
        const log_record_t* r = (const log_record_t*)(XIP_BASE + LOG_FLASH_START + i * FLASH_SECTOR_SIZE);
        if (r->magic == LOG_MAGIC && r->type == LOG_BOOT && r->c > newest) {
            newest = r->c;
            slot = (i + 1) % LOG_SECTORS;
        }
    }
    log_offset = LOG_FLASH_START + slot * FLASH_SECTOR_SIZE;

    uint32_t irq = save_and_disable_interrupts();
    flash_range_erase(log_offset, FLASH_SECTOR_SIZE);
    restore_interrupts(irq);

    memset(page, 0xFF, sizeof(page));
    boot_log_add(LOG_BOOT, watchdog_caused_reboot() ? 2 : 1, 0, newest + 1);
    flush();
}

void boot_log_add(log_type_t type, uint8_t a, uint16_t b, uint32_t c) {
    if (page_index >= PAGES) return;    // Sector full, keep the oldest events
    page[used++] = (log_record_t){ .ms = now_ms(), .magic = LOG_MAGIC, .type = type, .a = a, .b = b, .c = c };
    if (!dirty) { dirty = true; dirty_since = now_ms(); }
    if (used == RECORDS_PER_PAGE) {
        flush();
        page_index++;
        used = 0;
        memset(page, 0xFF, sizeof(page));
    }
}

void boot_log_task(void) {
    if (dirty && now_ms() - dirty_since >= FLUSH_DELAY_MS) flush();
}
