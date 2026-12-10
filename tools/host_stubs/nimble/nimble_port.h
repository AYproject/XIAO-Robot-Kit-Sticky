#pragma once

#include <stdint.h>
struct ble_npl_event { int unused; };
struct ble_npl_callout { void (*callback)(struct ble_npl_event *); };
void *nimble_port_get_dflt_eventq(void);
void ble_npl_callout_init(struct ble_npl_callout *, void *, void (*)(struct ble_npl_event *), void *);
int ble_npl_callout_reset(struct ble_npl_callout *, uint32_t);
void ble_npl_callout_stop(struct ble_npl_callout *);
static inline uint32_t ble_npl_time_ms_to_ticks32(uint32_t ms) { return ms; }
