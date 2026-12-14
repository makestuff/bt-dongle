#include "identity_store.h"

#include <stdio.h>
#include <string.h>

#include "hardware/flash.h"
#include "pico/btstack_flash_bank.h"
#include "pico/flash.h"

// One sector, just below the two macro sectors (which are just below BTstack's bond storage).
#define IDENTITY_FLASH_OFFSET (PICO_FLASH_BANK_STORAGE_OFFSET - 3 * FLASH_SECTOR_SIZE)
#define IDENTITY_MAGIC 0x31444931u // "1DI1"

typedef struct {
    uint32_t magic;
    uint8_t present; // 0 = no override, 1 = addr is valid
    uint8_t addr[6];
    uint8_t pad;
    uint32_t crc;
} identity_record_t;

static union {
    identity_record_t record;
    uint8_t bytes[FLASH_PAGE_SIZE];
} ram;

static bool dirty;

static uint32_t crc32(const void *data, size_t len) {
    const uint8_t *p = data;
    uint32_t crc = 0xffffffffu;
    while (len--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++) crc = (crc >> 1) ^ (0xedb88320u & -(crc & 1));
    }
    return ~crc;
}

static const identity_record_t *flash_record(void) {
    return (const identity_record_t *) (XIP_BASE + IDENTITY_FLASH_OFFSET);
}

void identity_store_init(void) {
    const identity_record_t *f = flash_record();
    if (f->magic == IDENTITY_MAGIC && f->crc == crc32(f, offsetof(identity_record_t, crc))) {
        ram.record = *f;
    } else {
        memset(&ram, 0, sizeof(ram));
        ram.record.magic = IDENTITY_MAGIC;
    }
    if (ram.record.present) {
        printf("identity: using cloned address %02x:%02x:%02x:%02x:%02x:%02x\n", ram.record.addr[0],
               ram.record.addr[1], ram.record.addr[2], ram.record.addr[3], ram.record.addr[4], ram.record.addr[5]);
    }
}

bool identity_store_get(bd_addr_t addr) {
    if (!ram.record.present) return false;
    memcpy(addr, ram.record.addr, 6);
    return true;
}

void identity_store_set(const bd_addr_t addr) {
    if (addr) {
        ram.record.present = 1;
        memcpy(ram.record.addr, addr, 6);
    } else {
        ram.record.present = 0;
        memset(ram.record.addr, 0, 6);
    }
    dirty = true;
}

bool identity_store_saving(void) {
    return dirty;
}

static void write_sector(void *param) {
    (void) param;
    flash_range_erase(IDENTITY_FLASH_OFFSET, FLASH_SECTOR_SIZE);
    flash_range_program(IDENTITY_FLASH_OFFSET, ram.bytes, sizeof(ram.bytes));
}

void identity_store_task(void) {
    if (!dirty) return;
    dirty = false;
    ram.record.crc = crc32(&ram.record, offsetof(identity_record_t, crc));
    int rc = flash_safe_execute(write_sector, NULL, 100);
    if (rc != PICO_OK || memcmp(flash_record(), &ram.record, sizeof(ram.record)) != 0) {
        printf("identity: flash write failed (%d)\n", rc);
    }
}
