#include <zephyr/kernel.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>

#include <zephyr/logging/log.h>

#include <ble_sample_service.h>

LOG_MODULE_REGISTER(ble_sample, LOG_LEVEL_INF);

/*
 * UUIDs (128-bit, vendor specific)
 * Service:  12345678-1234-5678-1234-56789abcdef0
 * Char FFF1: Sample Data (Read/Notify)
 * Char FFF2: String Data (Read/Notify)
 * Char FFF3: Command (Write)
 */
static struct bt_uuid_128 sample_svc_uuid = BT_UUID_INIT_128(
	BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x5678, 0x1234, 0x56789abcdef0));

static struct bt_uuid_128 sample_chr_uuid = BT_UUID_INIT_128(
	BT_UUID_128_ENCODE(0x0000fff1, 0x0000, 0x1000, 0x8000, 0x00805f9b34fb));

static struct bt_uuid_128 sample_str_uuid = BT_UUID_INIT_128(
	BT_UUID_128_ENCODE(0x0000fff2, 0x0000, 0x1000, 0x8000, 0x00805f9b34fb));

static struct bt_uuid_128 sample_cmd_uuid = BT_UUID_INIT_128(
	BT_UUID_128_ENCODE(0x0000fff3, 0x0000, 0x1000, 0x8000, 0x00805f9b34fb));

static struct makesense_sample_packet s_last_packet;
static char s_last_string[32] = {0};
static atomic_t g_notify_enabled;
static atomic_t g_str_notify_enabled;

/* Command callback */
static ble_command_callback_t s_cmd_callback = NULL;

static ssize_t read_sample(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			   void *buf, uint16_t len, uint16_t offset)
{
	return bt_gatt_attr_read(conn, attr, buf, len, offset, &s_last_packet,
				 sizeof(s_last_packet));
}

static ssize_t read_string(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			   void *buf, uint16_t len, uint16_t offset)
{
	const char *value = (const char *)attr->user_data;
	return bt_gatt_attr_read(conn, attr, buf, len, offset, (void *)value,
				 strlen(value));
}

static ssize_t write_command(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			     const void *buf, uint16_t len, uint16_t offset, uint8_t flags)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(attr);
	ARG_UNUSED(offset);
	ARG_UNUSED(flags);

	if (len < 1) {
		return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
	}

	uint8_t cmd = ((const uint8_t *)buf)[0];
	LOG_INF("BLE Command received: 0x%02x", cmd);

	if (s_cmd_callback != NULL) {
		s_cmd_callback(cmd);
	}

	return len;
}

static void ccc_cfg_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
	ARG_UNUSED(attr);
	atomic_set(&g_notify_enabled, (value == BT_GATT_CCC_NOTIFY) ? 1 : 0);
	LOG_INF("notify %s", atomic_get(&g_notify_enabled) ? "enabled" : "disabled");
}

static void str_ccc_cfg_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
	ARG_UNUSED(attr);
	atomic_set(&g_str_notify_enabled, (value == BT_GATT_CCC_NOTIFY) ? 1 : 0);
	LOG_INF("str notify %s", atomic_get(&g_str_notify_enabled) ? "enabled" : "disabled");
}

BT_GATT_SERVICE_DEFINE(sample_svc,
	BT_GATT_PRIMARY_SERVICE(&sample_svc_uuid),
	/* Characteristic FFF1: Binary Struct (Read/Notify) */
	BT_GATT_CHARACTERISTIC(&sample_chr_uuid.uuid,
		BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
		BT_GATT_PERM_READ,
		read_sample,
		NULL,
		NULL),
	BT_GATT_CUD("RawData", BT_GATT_PERM_READ),
	BT_GATT_CCC(ccc_cfg_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),
	/* Characteristic FFF2: String (Read/Notify) */
	BT_GATT_CHARACTERISTIC(&sample_str_uuid.uuid,
		BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
		BT_GATT_PERM_READ,
		read_string,
		NULL,
		s_last_string),
	BT_GATT_CUD("Status", BT_GATT_PERM_READ),
	BT_GATT_CCC(str_ccc_cfg_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),
	/* Characteristic FFF3: Command (Write) */
	BT_GATT_CHARACTERISTIC(&sample_cmd_uuid.uuid,
		BT_GATT_CHRC_WRITE | BT_GATT_CHRC_WRITE_WITHOUT_RESP,
		BT_GATT_PERM_WRITE,
		NULL,
		write_command,
		NULL),
	BT_GATT_CUD("Command", BT_GATT_PERM_READ)
);

#define SAMPLE_VALUE_ATTR_INDEX 2
#define STRING_VALUE_ATTR_INDEX 6

int ble_sample_service_init(void)
{
	atomic_clear(&g_notify_enabled);
	atomic_clear(&g_str_notify_enabled);
	return 0;
}

void ble_set_command_callback(ble_command_callback_t cb)
{
	s_cmd_callback = cb;
}

int ble_sample_notify(const struct makesense_sample_packet *packet)
{
	if (packet == NULL) {
		return -EINVAL;
	}

	/* Store for Read requests */
	s_last_packet = *packet;

	if (!atomic_get(&g_notify_enabled)) {
		return -EACCES;
	}

	return bt_gatt_notify(NULL, &sample_svc.attrs[SAMPLE_VALUE_ATTR_INDEX], packet, sizeof(*packet));
}

int ble_string_notify(const char *str)
{
	if (str == NULL) {
		return -EINVAL;
	}

	/* Store for Read requests (truncated to buffer size) */
	strncpy(s_last_string, str, sizeof(s_last_string) - 1);
	s_last_string[sizeof(s_last_string) - 1] = '\0';

	if (!atomic_get(&g_str_notify_enabled)) {
		return -EACCES;
	}

	return bt_gatt_notify(NULL, &sample_svc.attrs[STRING_VALUE_ATTR_INDEX], s_last_string, strlen(s_last_string));
}

