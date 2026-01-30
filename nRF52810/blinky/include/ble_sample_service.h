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

/* BLE Command Codes (写入 FFF3 Characteristic) */
#define BLE_CMD_TRIGGER_ZERO   0x01  /* 触发调零 */
#define BLE_CMD_STOP_SAMPLING  0x02  /* (预留) 停止采样 */
#define BLE_CMD_START_SAMPLING 0x03  /* (预留) 开始采样 */

/* 命令回调函数类型 */
typedef void (*ble_command_callback_t)(uint8_t cmd);

int ble_sample_service_init(void);
int ble_sample_notify(const struct makesense_sample_packet *packet);
int ble_string_notify(const char *str);
void ble_set_command_callback(ble_command_callback_t cb);

#ifdef __cplusplus
}
#endif
