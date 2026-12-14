#include "macro_store.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "hardware/flash.h"
#include "pico/btstack_flash_bank.h"
#include "pico/flash.h"

// Two sectors, written alternately: each save goes to the sector not holding the newest valid
// record, so a power cut during a save leaves the previous macros intact.
#define MACRO_FLASH_OFFSET (PICO_FLASH_BANK_STORAGE_OFFSET - 2 * FLASH_SECTOR_SIZE)
#define MACRO_MAGIC 0x3152434du // "MCR1"

typedef struct {
    uint32_t magic;
    uint32_t sequence; // incremented by every save; the newest valid record wins
    uint8_t len[MACRO_SLOTS];
    uint8_t strokes[MACRO_SLOTS][MACRO_MAX_LEN];
    uint32_t crc; // CRC-32 of every byte before this field
} macro_record_t;

// The RAM copy, padded to whole flash pages so it can be programmed directly.
static union {
    macro_record_t record;
    uint8_t bytes[(sizeof(macro_record_t) + FLASH_PAGE_SIZE - 1) / FLASH_PAGE_SIZE * FLASH_PAGE_SIZE];
} ram;
_Static_assert(sizeof(ram) <= FLASH_SECTOR_SIZE, "macro record must fit in one flash sector");

static unsigned current_sector; // sector holding the newest valid record (or the one to replace)
static bool dirty;
static bool failed;

static uint32_t crc32(const void *data, size_t len) {
    const uint8_t *p = data;
    uint32_t crc = 0xffffffffu;
    while (len--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++) crc = (crc >> 1) ^ (0xedb88320u & -(crc & 1));
    }
    return ~crc;
}

static const macro_record_t *flash_record(unsigned sector) {
    return (const macro_record_t *) (XIP_BASE + MACRO_FLASH_OFFSET + sector * FLASH_SECTOR_SIZE);
}

static bool record_valid(const macro_record_t *r) {
    return r->magic == MACRO_MAGIC && r->crc == crc32(r, offsetof(macro_record_t, crc));
}

void macro_store_init(void) {
    extern char __flash_binary_end;
    if ((uintptr_t) &__flash_binary_end - XIP_BASE > MACRO_FLASH_OFFSET) {
        printf("macros: firmware overlaps macro storage, macros disabled\n");
        failed = true;
        return;
    }

    const macro_record_t *a = flash_record(0), *b = flash_record(1);
    bool a_ok = record_valid(a), b_ok = record_valid(b);
    if (a_ok && b_ok) current_sector = (int32_t) (b->sequence - a->sequence) > 0 ? 1 : 0;
    else if (b_ok) current_sector = 1;
    else current_sector = 0;

    if (a_ok || b_ok) {
        ram.record = *flash_record(current_sector);
    } else {
        memset(&ram, 0, sizeof(ram));
        ram.record.magic = MACRO_MAGIC;
    }

    unsigned bound = 0;
    for (unsigned i = 0; i < MACRO_SLOTS; i++) bound += ram.record.len[i] != 0;
    printf("macros: %u of %u slots bound\n", bound, MACRO_SLOTS);
}

uint8_t macro_store_get(unsigned slot, const uint8_t **strokes) {
    if (slot >= MACRO_SLOTS) return 0;
    *strokes = ram.record.strokes[slot];
    return ram.record.len[slot];
}

bool macro_store_set(unsigned slot, const uint8_t *strokes, uint8_t len) {
    if (slot >= MACRO_SLOTS || failed) return false;
    for (unsigned i = 0; i < len; i++) {
        if ((strokes[i] & MACRO_STROKE_USAGE_MASK) < 0x04) return false;
    }
    ram.record.len[slot] = len;
    memcpy(ram.record.strokes[slot], strokes, len);
    memset(ram.record.strokes[slot] + len, 0, MACRO_MAX_LEN - len);
    dirty = true;
    return true;
}

bool macro_store_saving(void) {
    return dirty;
}

bool macro_store_failed(void) {
    return failed;
}

static void write_sector(void *param) {
    uint32_t offset = MACRO_FLASH_OFFSET + *(unsigned *) param * FLASH_SECTOR_SIZE;
    flash_range_erase(offset, FLASH_SECTOR_SIZE);
    flash_range_program(offset, ram.bytes, sizeof(ram.bytes));
}

void macro_store_task(void) {
    if (!dirty) return;
    dirty = false;

    unsigned target = current_sector ^ 1;
    ram.record.sequence++;
    ram.record.crc = crc32(&ram.record, offsetof(macro_record_t, crc));

    int rc = flash_safe_execute(write_sector, &target, 100);
    if (rc == PICO_OK && memcmp(flash_record(target), &ram.record, sizeof(ram.record)) == 0) {
        current_sector = target;
        printf("macros: saved (sector %u, sequence %lu)\n", target, (unsigned long) ram.record.sequence);
    } else {
        failed = true;
        printf("macros: flash write failed (%d)\n", rc);
    }
}
