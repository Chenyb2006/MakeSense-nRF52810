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
 * Char:     0000fff1-0000-1000-8000-00805f9b34fb
 */
static struct bt_uuid_128 sample_svc_uuid = BT_UUID_INIT_128(
	BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x5678, 0x1234, 0x56789abcdef0));

static struct bt_uuid_128 sample_chr_uuid = BT_UUID_INIT_128(
	BT_UUID_128_ENCODE(0x0000fff1, 0x0000, 0x1000, 0x8000, 0x00805f9b34fb));

static struct makesense_sample_packet s_last_packet;
static atomic_t g_notify_enabled;

static ssize_t read_sample(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			   void *buf, uint16_t len, uint16_t offset)
{
	return bt_gatt_attr_read(conn, attr, buf, len, offset, &s_last_packet,
				 sizeof(s_last_packet));
}

static void ccc_cfg_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
	ARG_UNUSED(attr);
	atomic_set(&g_notify_enabled, (value == BT_GATT_CCC_NOTIFY) ? 1 : 0);
	LOG_INF("notify %s", atomic_get(&g_notify_enabled) ? "enabled" : "disabled");
}

BT_GATT_SERVICE_DEFINE(sample_svc,
	BT_GATT_PRIMARY_SERVICE(&sample_svc_uuid),
	BT_GATT_CHARACTERISTIC(&sample_chr_uuid.uuid,
		BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
		BT_GATT_PERM_READ,
		read_sample,
		NULL,
		NULL),
	BT_GATT_CCC(ccc_cfg_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE));

#define SAMPLE_VALUE_ATTR_INDEX 2

int ble_sample_service_init(void)
{
	atomic_clear(&g_notify_enabled);
	return 0;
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
