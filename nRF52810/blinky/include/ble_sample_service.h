#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * MakeSense sample notification packet (little-endian, fixed size).
 * Keep this small to fit nRF52810 constraints and reduce airtime.
 */
struct __packed makesense_sample_packet {
	uint32_t uptime_ms;
	int32_t adj_raw;
	int32_t adj_uv;
	int16_t temp_centi_c;
	uint16_t flags;
};

int ble_sample_service_init(void);
int ble_sample_notify(const struct makesense_sample_packet *packet);

#ifdef __cplusplus
}
#endif
