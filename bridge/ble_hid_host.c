// BLE HID-over-GATT host for the bridge. Connection policy:
//   - While disconnected, scan continuously (passive).
//   - Connect to a bonded device whenever it advertises (automatic reconnection), or, only while
//     the pairing window is open (BOOTSEL), to an unbonded device that advertises the HID service
//     in discoverable (pairing) mode.
//   - On connection, request security: bonded devices re-encrypt, new ones pair (Just Works),
//     then discover the HID service in Report mode and subscribe to all input reports.
// Callbacks only decode reports and push events; they never touch USB.

#include "ble_hid_host.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "btstack.h"
#include "bridge_gatt.h"
#include "hid_event_queue.h"
#include "hid_report_decoder.h"
#include "identity_store.h"

#define CONNECT_TIMEOUT_MS 5000 // device stopped advertising before the connection completed
#define SETUP_TIMEOUT_MS 20000  // security plus HID discovery took too long
#define RETRY_BACKOFF_MS 5000   // ignore a device for this long after a failed attempt
#define AD_FLAGS_DISCOVERABLE 0x03 // LE Limited | LE General Discoverable

typedef enum {
    STATE_OFF,
    STATE_SCANNING,
    STATE_CONNECTING,
    STATE_SECURING,
    STATE_DISCOVERING,
    STATE_READY,
} state_t;

static const char *const state_names[] = { "off", "scanning", "connecting", "securing", "discovering HID", "ready" };

static state_t state;
static bd_addr_t peer_addr;
static bd_addr_type_t peer_addr_type;
static bool peer_bonded;
static hci_con_handle_t con_handle = HCI_CON_HANDLE_INVALID;
static uint16_t hids_cid;
static btstack_timer_source_t timer;
static uint8_t hid_descriptor_storage[512];

static bd_addr_t backoff_addr;
static uint32_t backoff_until_ms;

static bool pairing_window;
static uint32_t pairing_window_until_ms;

static bool log_reports;

// LED output report. hids_host keeps a pointer to the buffer until the write completes, so
// alternate between two buffers and only switch after a write was accepted.
static int led_report_id = -1;
static uint8_t led_buffers[2];
static unsigned led_buffer_index;
static int leds_sent = -1;

static btstack_packet_callback_registration_t hci_event_registration;
static btstack_packet_callback_registration_t sm_event_registration;

static void push_event(hid_event_type_t type) {
    hid_event_t event = { .type = type };
    hid_event_queue_push(&event);
}

static void set_timer(uint32_t ms, void (*handler)(btstack_timer_source_t *)) {
    btstack_run_loop_remove_timer(&timer);
    btstack_run_loop_set_timer_handler(&timer, handler);
    btstack_run_loop_set_timer(&timer, ms);
    btstack_run_loop_add_timer(&timer);
}

static void back_off_peer(void) {
    bd_addr_copy(backoff_addr, peer_addr);
    backoff_until_ms = btstack_run_loop_get_time_ms() + RETRY_BACKOFF_MS;
}

static bool in_backoff(const bd_addr_t addr) {
    return bd_addr_cmp(addr, backoff_addr) == 0 && (int32_t) (btstack_run_loop_get_time_ms() - backoff_until_ms) < 0;
}

static void start_scan(void) {
    state = STATE_SCANNING;
    gap_set_scan_parameters(0, 48, 48); // passive, 30 ms interval and window
    gap_start_scan();
}

static bool is_bonded(bd_addr_type_t addr_type, const bd_addr_t addr) {
    for (int i = 0; i < le_device_db_max_count(); i++) {
        int entry_type;
        bd_addr_t entry_addr;
        sm_key_t irk;
        le_device_db_info(i, &entry_type, entry_addr, irk);
        if (entry_type == (int) addr_type && bd_addr_cmp(entry_addr, addr) == 0) return true;
    }
    return false;
}

static bool advertises_pairable_hid(const uint8_t *packet) {
    const uint8_t *data = gap_event_advertising_report_get_data(packet);
    uint8_t len = gap_event_advertising_report_get_data_length(packet);
    if (!ad_data_contains_uuid16(len, data, ORG_BLUETOOTH_SERVICE_HUMAN_INTERFACE_DEVICE)) return false;
    ad_context_t context;
    for (ad_iterator_init(&context, len, data); ad_iterator_has_more(&context); ad_iterator_next(&context)) {
        if (ad_iterator_get_data_type(&context) == BLUETOOTH_DATA_TYPE_FLAGS && ad_iterator_get_data_len(&context) >= 1) {
            return (ad_iterator_get_data(&context)[0] & AD_FLAGS_DISCOVERABLE) != 0;
        }
    }
    return false;
}

static void connect_timeout(btstack_timer_source_t *ts) {
    (void) ts;
    if (state != STATE_CONNECTING) return;
    printf("ble: connection attempt timed out\n");
    gap_connect_cancel();
    back_off_peer();
    start_scan();
}

static void setup_timeout(btstack_timer_source_t *ts) {
    (void) ts;
    if (state != STATE_SECURING && state != STATE_DISCOVERING) return;
    printf("ble: setup timed out while %s, disconnecting\n", state_names[state]);
    gap_disconnect(con_handle);
}

static void connect_to(const bd_addr_t addr, bd_addr_type_t addr_type, bool bonded) {
    gap_stop_scan();
    bd_addr_copy(peer_addr, addr);
    peer_addr_type = addr_type;
    peer_bonded = bonded;
    state = STATE_CONNECTING;
    printf("ble: found %s %s, connecting\n", bonded ? "bonded keyboard" : "HID device in pairing mode", bd_addr_to_str(addr));
    set_timer(CONNECT_TIMEOUT_MS, connect_timeout);
    gap_connect(addr, addr_type);
}

static void hids_event_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void) packet_type;
    (void) channel;
    (void) size;
    if (hci_event_packet_get_type(packet) != HCI_EVENT_GATTSERVICE_META) return;

    switch (hci_event_gattservice_meta_get_subevent_code(packet)) {
    case GATTSERVICE_SUBEVENT_HID_SERVICE_CONNECTED: {
        uint8_t status = gattservice_subevent_hid_service_connected_get_status(packet);
        if (status != ERROR_CODE_SUCCESS) {
            printf("ble: HID service discovery failed (status 0x%02x), disconnecting\n", status);
            gap_disconnect(con_handle);
            break;
        }
        btstack_run_loop_remove_timer(&timer);
        state = STATE_READY;
        led_report_id = hid_report_led_output_id(hids_host_descriptor_storage_get_descriptor_data(hids_cid, 0),
                                                 hids_host_descriptor_storage_get_descriptor_len(hids_cid, 0));
        leds_sent = -1; // send the host's current LED state
        push_event(HID_EVENT_SOURCE_CONNECTED);
        printf("ble: keyboard ready (%u HID service(s), LED output report %d)\n",
               gattservice_subevent_hid_service_connected_get_num_instances(packet), led_report_id);
        break;
    }
    case GATTSERVICE_SUBEVENT_HID_REPORT: {
        uint8_t service = gattservice_subevent_hid_report_get_service_index(packet);
        if (log_reports) {
            const uint8_t *report = gattservice_subevent_hid_report_get_report(packet);
            uint16_t len = gattservice_subevent_hid_report_get_report_len(packet);
            printf("ble: report");
            for (uint16_t i = 0; i < len; i++) printf(" %02x", report[i]);
            printf("\n");
        }
        hid_event_t events[2];
        int count = hid_report_decode(hids_host_descriptor_storage_get_descriptor_data(hids_cid, service),
                                      hids_host_descriptor_storage_get_descriptor_len(hids_cid, service),
                                      gattservice_subevent_hid_report_get_report(packet),
                                      gattservice_subevent_hid_report_get_report_len(packet), events);
        for (int i = 0; i < count; i++) hid_event_queue_push(&events[i]);
        break;
    }
    case GATTSERVICE_SUBEVENT_HID_REPORT_WRITTEN: // carries no ATT status
        printf("ble: LED report write finished\n");
        break;
    default:
        break;
    }
}

static void start_hid_discovery(void) {
    state = STATE_DISCOVERING;
    uint8_t status = hids_host_connect(con_handle, hids_event_handler, HID_PROTOCOL_MODE_REPORT, &hids_cid);
    if (status != ERROR_CODE_SUCCESS) {
        printf("ble: cannot start HID discovery (status 0x%02x), disconnecting\n", status);
        gap_disconnect(con_handle);
    }
}

static void hci_event_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void) channel;
    (void) size;
    if (packet_type != HCI_EVENT_PACKET) return;

    switch (hci_event_packet_get_type(packet)) {
    case HCI_EVENT_COMMAND_COMPLETE:
        // The CYW43 transport sets the controller address (Wi-Fi MAC + 1) when it opens, early in
        // the power-on sequence. Override it here, after the controller reports its version and
        // before BTstack programs the address, so a cloned dongle uses the original's address.
        if (hci_event_command_complete_get_command_opcode(packet) == HCI_OPCODE_HCI_READ_LOCAL_VERSION_INFORMATION) {
            bd_addr_t clone;
            if (identity_store_get(clone)) hci_set_bd_addr(clone);
        }
        break;

    case BTSTACK_EVENT_STATE:
        if (btstack_event_state_get_state(packet) != HCI_STATE_WORKING) break;
        printf("ble: up, %d bonded device(s), scanning\n", le_device_db_count());
        start_scan();
        break;

    case GAP_EVENT_ADVERTISING_REPORT: {
        if (state != STATE_SCANNING) break;
        // 0 = connectable undirected (ADV_IND), 1 = connectable directed (ADV_DIRECT_IND)
        if (gap_event_advertising_report_get_advertising_event_type(packet) > 1) break;
        bd_addr_t addr;
        gap_event_advertising_report_get_address(packet, addr);
        bd_addr_type_t addr_type = (bd_addr_type_t) gap_event_advertising_report_get_address_type(packet);
        if (in_backoff(addr)) break;
        bool bonded = is_bonded(addr_type, addr);
        if (bonded || (ble_hid_host_pairing_window_open() && advertises_pairable_hid(packet))) {
            connect_to(addr, addr_type, bonded);
        }
        break;
    }

    case HCI_EVENT_META_GAP:
        if (hci_event_gap_meta_get_subevent_code(packet) != GAP_SUBEVENT_LE_CONNECTION_COMPLETE) break;
        if (state != STATE_CONNECTING) break;
        btstack_run_loop_remove_timer(&timer);
        if (gap_subevent_le_connection_complete_get_status(packet) != ERROR_CODE_SUCCESS) {
            printf("ble: connection failed (status 0x%02x)\n", gap_subevent_le_connection_complete_get_status(packet));
            back_off_peer();
            start_scan();
            break;
        }
        con_handle = gap_subevent_le_connection_complete_get_connection_handle(packet);
        state = STATE_SECURING;
        set_timer(SETUP_TIMEOUT_MS, setup_timeout);
        sm_request_pairing(con_handle); // re-encrypts with a bonded device, pairs with a new one
        break;

    case HCI_EVENT_DISCONNECTION_COMPLETE: {
        if (hci_event_disconnection_complete_get_connection_handle(packet) != con_handle) break;
        bool was_ready = state == STATE_READY;
        con_handle = HCI_CON_HANDLE_INVALID;
        hids_cid = 0;
        led_report_id = -1;
        btstack_run_loop_remove_timer(&timer);
        push_event(HID_EVENT_SOURCE_DISCONNECTED);
        printf("ble: disconnected (reason 0x%02x)\n", hci_event_disconnection_complete_get_reason(packet));
        if (!was_ready) back_off_peer();
        start_scan();
        break;
    }

    default:
        break;
    }
}

static void sm_event_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size) {
    (void) channel;
    (void) size;
    if (packet_type != HCI_EVENT_PACKET) return;

    switch (hci_event_packet_get_type(packet)) {
    case SM_EVENT_JUST_WORKS_REQUEST:
        printf("ble: pairing (Just Works)\n");
        sm_just_works_confirm(sm_event_just_works_request_get_handle(packet));
        break;
    case SM_EVENT_NUMERIC_COMPARISON_REQUEST:
        printf("ble: pairing (numeric comparison, auto-confirmed)\n");
        sm_numeric_comparison_confirm(sm_event_numeric_comparison_request_get_handle(packet));
        break;
    case SM_EVENT_PASSKEY_DISPLAY_NUMBER:
        printf("ble: type %06" PRIu32 " on the keyboard, then Enter\n", sm_event_passkey_display_number_get_passkey(packet));
        break;
    case SM_EVENT_PAIRING_COMPLETE:
        if (sm_event_pairing_complete_get_handle(packet) != con_handle) break;
        if (sm_event_pairing_complete_get_status(packet) == ERROR_CODE_SUCCESS) {
            printf("ble: paired and bonded with %s\n", bd_addr_to_str(peer_addr));
            if (pairing_window) {
                pairing_window = false;
                printf("ble: pairing window closed\n");
            }
            start_hid_discovery();
        } else {
            printf("ble: pairing failed (status 0x%02x, reason %u)\n", sm_event_pairing_complete_get_status(packet),
                   sm_event_pairing_complete_get_reason(packet));
            gap_disconnect(con_handle);
        }
        break;
    case SM_EVENT_REENCRYPTION_COMPLETE: {
        if (sm_event_reencryption_complete_get_handle(packet) != con_handle) break;
        uint8_t status = sm_event_reencryption_complete_get_status(packet);
        if (status == ERROR_CODE_SUCCESS) {
            printf("ble: re-encrypted with stored bond\n");
            start_hid_discovery();
        } else {
            // The keyboard no longer has our keys (it was paired elsewhere): drop the stale bond so
            // it can be paired again when it is next in pairing mode.
            printf("ble: re-encryption failed (status 0x%02x)%s\n", status,
                   status == ERROR_CODE_PIN_OR_KEY_MISSING ? ", deleting stale bond" : "");
            if (status == ERROR_CODE_PIN_OR_KEY_MISSING) gap_delete_bonding(peer_addr_type, peer_addr);
            gap_disconnect(con_handle);
        }
        break;
    }
    default:
        break;
    }
}

void ble_hid_host_init(void) {
    l2cap_init();

    // Same security settings as the validated hog_host_demo: LE Legacy Just Works with bonding
    // for keyboards without input/output (the K65), passkey shown on the console otherwise.
    sm_init();
    sm_set_secure_connections_only_mode(false); // BTstack 1.8.2 defaults to SC Only
    sm_set_io_capabilities(IO_CAPABILITY_DISPLAY_ONLY);
    sm_set_authentication_requirements(SM_AUTHREQ_BONDING);

    gatt_client_init();
    att_server_init(profile_data, NULL, NULL); // some peripherals read our GAP name
    hids_host_init(hid_descriptor_storage, sizeof(hid_descriptor_storage));

    hci_event_registration.callback = hci_event_handler;
    hci_add_event_handler(&hci_event_registration);
    sm_event_registration.callback = sm_event_handler;
    sm_add_event_handler(&sm_event_registration);

    hci_power_control(HCI_POWER_ON);
}

void ble_hid_host_open_pairing_window(uint32_t ms) {
    pairing_window = true;
    pairing_window_until_ms = btstack_run_loop_get_time_ms() + ms;
    printf("ble: pairing window open for %" PRIu32 " s: put the keyboard in pairing mode\n", ms / 1000);
}

bool ble_hid_host_pairing_window_open(void) {
    if (pairing_window && (int32_t) (btstack_run_loop_get_time_ms() - pairing_window_until_ms) >= 0) {
        pairing_window = false;
        printf("ble: pairing window closed\n");
    }
    return pairing_window;
}

void ble_hid_host_toggle_report_logging(void) {
    log_reports = !log_reports;
    printf("ble: report logging %s\n", log_reports ? "on" : "off");
}

bool ble_hid_host_connected(void) {
    return state == STATE_READY;
}

void ble_hid_host_set_leds(uint8_t leds) {
    if (state != STATE_READY || led_report_id < 0 || leds == leds_sent) return;
    uint8_t *buffer = &led_buffers[led_buffer_index ^ 1];
    *buffer = leds;
    if (hids_host_send_write_report(hids_cid, (uint8_t) led_report_id, HID_REPORT_TYPE_OUTPUT, buffer, 1) ==
        ERROR_CODE_SUCCESS) {
        led_buffer_index ^= 1;
        leds_sent = leds;
        printf("ble: sending LEDs 0x%02x to keyboard\n", leds);
    }
}

void ble_hid_host_forget_bonds(void) {
    for (int i = 0; i < le_device_db_max_count(); i++) {
        int entry_type;
        bd_addr_t entry_addr;
        sm_key_t irk;
        le_device_db_info(i, &entry_type, entry_addr, irk);
        if (entry_type != BD_ADDR_TYPE_UNKNOWN) gap_delete_bonding((bd_addr_type_t) entry_type, entry_addr);
    }
    printf("ble: all bonds deleted\n");
    if (con_handle != HCI_CON_HANDLE_INVALID) gap_disconnect(con_handle);
}

void ble_hid_host_print_status(void) {
    bd_addr_t local;
    gap_local_bd_addr(local);
    printf("ble: local address %s\n", bd_addr_to_str(local));
    printf("ble: %s", state_names[state]);
    if (state >= STATE_CONNECTING) printf(" %s (%s)", bd_addr_to_str(peer_addr), peer_bonded ? "bonded" : "new");
    printf(", %d bonded device(s), pairing window %s\n", le_device_db_count(),
           ble_hid_host_pairing_window_open() ? "open" : "closed");
}
