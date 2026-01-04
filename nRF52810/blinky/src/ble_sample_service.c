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
 * Char:     12345678-1234-5678-1234-56789abcdef1
 */
static struct bt_uuid_128 sample_svc_uuid = BT_UUID_INIT_128(
	BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x5678, 0x1234, 0x56789abcdef0));

static struct bt_uuid_128 sample_chr_uuid = BT_UUID_INIT_128(
	BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x5678, 0x1234, 0x56789abcdef1));

static atomic_t g_notify_enabled;

static void ccc_cfg_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
	ARG_UNUSED(attr);
	atomic_set(&g_notify_enabled, (value == BT_GATT_CCC_NOTIFY) ? 1 : 0);
	LOG_INF("notify %s", atomic_get(&g_notify_enabled) ? "enabled" : "disabled");
}

BT_GATT_SERVICE_DEFINE(sample_svc,
	BT_GATT_PRIMARY_SERVICE(&sample_svc_uuid),
	BT_GATT_CHARACTERISTIC(&sample_chr_uuid.uuid,
		BT_GATT_CHRC_NOTIFY,
		BT_GATT_PERM_NONE,
		NULL,
		NULL,
		NULL),
	BT_GATT_CCC(ccc_cfg_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE));

#define SAMPLE_VALUE_ATTR_INDEX 2

static void connected(struct bt_conn *conn, uint8_t err)
{
	if (err) {
		LOG_WRN("connected: err=0x%02x", err);
		return;
	}
	LOG_INF("connected");
}

static void disconnected(struct bt_conn *conn, uint8_t reason)
{
	ARG_UNUSED(conn);
	LOG_INF("disconnected: reason=0x%02x", reason);
}

static struct bt_conn_cb conn_callbacks = {
	.connected = connected,
	.disconnected = disconnected,
};

int ble_sample_service_init(void)
{
	atomic_clear(&g_notify_enabled);
	bt_conn_cb_register(&conn_callbacks);
	return 0;
}

int ble_sample_notify(const struct makesense_sample_packet *packet)
{
	if (packet == NULL) {
		return -EINVAL;
	}
	if (!atomic_get(&g_notify_enabled)) {
		return -EACCES;
	}

	return bt_gatt_notify(NULL, &sample_svc.attrs[SAMPLE_VALUE_ATTR_INDEX], packet, sizeof(*packet));
}
