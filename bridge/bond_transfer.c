// Export and import the dongle's BLE identity over the vendor channel. See docs/cloning.md.
//
// Blob format (little-endian), independent of the device:
//   header 12 bytes: magic "PFB1", version 1, entry_count, local_addr[6]
//   entry  53 bytes: addr_type, addr[6], irk[16], ltk[16], rand[8], ediv(2),
//                    key_size, authenticated, authorized, secure_connection
//
// Export (CFG_BOND_EXPORT): offset 0 rebuilds the snapshot from the live database, then each GET
// returns CFG_CHUNK_LEN bytes from the requested offset.
// Import: CFG_BOND_IMPORT_BEGIN clears staging, CFG_BOND_IMPORT_WRITE fills it, CFG_BOND_IMPORT_COMMIT
// validates it and, from the main loop, replaces the address override and bonds and reboots.

#include "bond_transfer.h"

#include <stdio.h>
#include <string.h>

#include "ble_hid_host.h"
#include "btstack.h"
#include "config_protocol.h"
#include "hardware/watchdog.h"
#include "identity_store.h"

#define BLOB_MAGIC "PFB1"
#define BLOB_VERSION 1
#define BLOB_HEADER_LEN 12
#define BLOB_ENTRY_LEN 53
#define MAX_ENTRIES 16 // NVM_NUM_DEVICE_DB_ENTRIES
#define BLOB_MAX_LEN (BLOB_HEADER_LEN + MAX_ENTRIES * BLOB_ENTRY_LEN)

static uint8_t export_blob[BLOB_MAX_LEN];
static uint16_t export_len;
static uint16_t export_offset;

static uint8_t import_blob[BLOB_MAX_LEN];
static uint16_t import_len; // bytes staged so far, or the committed length once import_pending

static bool bad_command;
static bool import_pending; // a valid blob is committed and waiting for the task to apply it
static bool rebooting;
static uint32_t reboot_at_ms;

// ---- export ----

static void build_export(void) {
    uint8_t *p = export_blob;
    memcpy(p, BLOB_MAGIC, 4);
    p[4] = BLOB_VERSION;
    uint8_t *count = &p[5];
    *count = 0;
    bd_addr_t local;
    gap_local_bd_addr(local);
    memcpy(&p[6], local, 6);
    p += BLOB_HEADER_LEN;

    for (int i = 0; i < le_device_db_max_count(); i++) {
        int addr_type;
        bd_addr_t addr;
        sm_key_t irk;
        le_device_db_info(i, &addr_type, addr, irk);
        if (addr_type == BD_ADDR_TYPE_UNKNOWN) continue;

        uint16_t ediv;
        uint8_t rand[8];
        sm_key_t ltk;
        int key_size, authenticated, authorized, secure_connection;
        le_device_db_encryption_get(i, &ediv, rand, ltk, &key_size, &authenticated, &authorized, &secure_connection);

        *p++ = (uint8_t) addr_type;
        memcpy(p, addr, 6); p += 6;
        memcpy(p, irk, 16); p += 16;
        memcpy(p, ltk, 16); p += 16;
        memcpy(p, rand, 8); p += 8;
        little_endian_store_16(p, 0, ediv); p += 2;
        *p++ = (uint8_t) key_size;
        *p++ = (uint8_t) authenticated;
        *p++ = (uint8_t) authorized;
        *p++ = (uint8_t) secure_connection;
        (*count)++;
    }
    export_len = (uint16_t) (p - export_blob);
}

// ---- import ----

static bool blob_valid(const uint8_t *b, uint16_t len) {
    if (len < BLOB_HEADER_LEN || memcmp(b, BLOB_MAGIC, 4) != 0 || b[4] != BLOB_VERSION) return false;
    return b[5] <= MAX_ENTRIES && len == BLOB_HEADER_LEN + b[5] * BLOB_ENTRY_LEN;
}

static void apply_import(void) {
    const uint8_t *b = import_blob;
    bd_addr_t local;
    memcpy(local, &b[6], 6);
    identity_store_set(local);

    ble_hid_host_forget_bonds(); // disconnect and clear the existing database

    const uint8_t *p = b + BLOB_HEADER_LEN;
    for (unsigned i = 0; i < b[5]; i++) {
        int addr_type = p[0];
        bd_addr_t addr;
        memcpy(addr, p + 1, 6);
        sm_key_t irk, ltk;
        memcpy(irk, p + 7, 16);
        memcpy(ltk, p + 23, 16);
        uint8_t rand[8];
        memcpy(rand, p + 39, 8);
        uint16_t ediv = little_endian_read_16(p, 47);
        int key_size = p[49], authenticated = p[50], authorized = p[51], secure_connection = p[52];
        p += BLOB_ENTRY_LEN;

        int index = le_device_db_add(addr_type, addr, irk);
        if (index < 0) {
            printf("bond: import failed to add entry %u\n", i);
            continue;
        }
        le_device_db_encryption_set(index, ediv, rand, ltk, key_size, authenticated, authorized, secure_connection);
    }
    printf("bond: imported %u bond(s) and cloned address; rebooting\n", b[5]);
}

// ---- protocol ----

bool bond_transfer_set(const uint8_t *r, uint16_t len) {
    if (len < CFG_HEADER_LEN) return false;
    uint16_t arg = little_endian_read_16(r, 2);
    uint8_t count = r[4];
    bool ok;
    switch (r[0]) {
    case CFG_BOND_EXPORT:
        if (arg == 0) build_export();
        export_offset = arg;
        ok = arg <= export_len;
        break;
    case CFG_BOND_IMPORT_BEGIN:
        import_len = 0;
        import_pending = false;
        ok = true;
        break;
    case CFG_BOND_IMPORT_WRITE:
        ok = count <= CFG_CHUNK_LEN && arg + count <= BLOB_MAX_LEN;
        if (ok) {
            memcpy(import_blob + arg, r + CFG_HEADER_LEN, count);
            if (arg + count > import_len) import_len = arg + count;
        }
        break;
    case CFG_BOND_IMPORT_COMMIT:
        ok = arg == import_len && blob_valid(import_blob, arg);
        if (ok) import_pending = true;
        break;
    default:
        return false; // not a bond command
    }
    bad_command = !ok;
    return true;
}

void bond_transfer_get(uint8_t *r) {
    r[1] = rebooting ? CFG_STATUS_REBOOTING : bad_command ? CFG_STATUS_BAD_COMMAND : CFG_STATUS_OK;
    r[2] = CFG_STREAM_BOND;
    little_endian_store_16(r, 4, export_offset);
    little_endian_store_16(r, 6, export_len);
    if (export_offset < export_len) {
        unsigned n = export_len - export_offset;
        memcpy(r + CFG_HEADER_LEN, export_blob + export_offset, n < CFG_CHUNK_LEN ? n : CFG_CHUNK_LEN);
    }
}

void bond_transfer_task(void) {
    if (import_pending && !rebooting) {
        import_pending = false;
        apply_import();
        rebooting = true;
        reboot_at_ms = btstack_run_loop_get_time_ms() + 500; // let the tool read the status first
    }
    if (rebooting && (int32_t) (btstack_run_loop_get_time_ms() - reboot_at_ms) >= 0) {
        watchdog_reboot(0, 0, 0);
    }
}
