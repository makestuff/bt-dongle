#ifndef HID_EVENT_QUEUE_H
#define HID_EVENT_QUEUE_H

// Bounded single-producer single-consumer queue of hid_event_t. The producer (Bluetooth
// callbacks) and consumer (main loop) may run in different contexts, such as an interrupt and
// thread mode, without locks.

#include <stdbool.h>

#include "hid_event.h"

#define HID_EVENT_QUEUE_LEN 32 // power of two

// Producer. Returns false when the queue is full: the event is dropped and the overflow flag set.
bool hid_event_queue_push(const hid_event_t *event);

// Consumer. Returns false when the queue is empty.
bool hid_event_queue_pop(hid_event_t *event);

// Consumer. Returns true once after one or more events were dropped, and clears the flag.
bool hid_event_queue_take_overflow(void);

#endif
