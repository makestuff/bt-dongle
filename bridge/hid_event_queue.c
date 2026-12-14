#include "hid_event_queue.h"

// head is written only by the consumer, tail only by the producer; both count up and wrap
// naturally. Acquire/release ordering makes the slot contents visible before the index moves.
static hid_event_t slots[HID_EVENT_QUEUE_LEN];
static unsigned head, tail;
static bool overflow;

bool hid_event_queue_push(const hid_event_t *event) {
    unsigned t = tail;
    if (t - __atomic_load_n(&head, __ATOMIC_ACQUIRE) == HID_EVENT_QUEUE_LEN) {
        __atomic_store_n(&overflow, true, __ATOMIC_RELEASE);
        return false;
    }
    slots[t % HID_EVENT_QUEUE_LEN] = *event;
    __atomic_store_n(&tail, t + 1, __ATOMIC_RELEASE);
    return true;
}

bool hid_event_queue_pop(hid_event_t *event) {
    unsigned h = head;
    if (h == __atomic_load_n(&tail, __ATOMIC_ACQUIRE)) return false;
    *event = slots[h % HID_EVENT_QUEUE_LEN];
    __atomic_store_n(&head, h + 1, __ATOMIC_RELEASE);
    return true;
}

bool hid_event_queue_take_overflow(void) {
    return __atomic_exchange_n(&overflow, false, __ATOMIC_ACQ_REL);
}
