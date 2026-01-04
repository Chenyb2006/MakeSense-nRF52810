/*
 * Copyright (c) 2016 Intel Corporation
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/logging/log.h>
#include <zephyr/logging/log_ctrl.h>
#include <zephyr/sys/printk.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/gap.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/uuid.h>
#include <SEGGER_RTT.h>

#include <stdint.h>

#include <ads1220.h>
#include <lmp91000.h>
#include <ble_sample_service.h>

/* 1000 msec = 1 sec */
#define SLEEP_TIME_MS 1000

/* The devicetree node identifier for the "led0" alias. */
#define LED0_NODE DT_ALIAS(led0)
/* Optional second LED (led1). */
#define LED1_NODE DT_ALIAS(led1)

#define ADS1220_NODE DT_ALIAS(ads1220)

#define LMP91000_NODE DT_ALIAS(lmp91000)

#define ZEPHYR_USER_NODE DT_PATH(zephyr_user)

#if DT_NODE_HAS_PROP(ZEPHYR_USER_NODE, lmp91000_en_gpios)
static const struct gpio_dt_spec lmp91000_en =
	GPIO_DT_SPEC_GET(ZEPHYR_USER_NODE, lmp91000_en_gpios);
#else
static const struct gpio_dt_spec lmp91000_en = {0};
#endif

#define I2C0_NODE DT_NODELABEL(i2c0)

#if !DT_NODE_EXISTS(LMP91000_NODE)
#error "LMP91000 devicetree alias 'lmp91000' is missing"
#endif

static const struct i2c_dt_spec lmp91000_i2c = I2C_DT_SPEC_GET(LMP91000_NODE);

static const struct gpio_dt_spec lmp91000_en_dt =
	GPIO_DT_SPEC_GET_OR(LMP91000_NODE, enable_gpios, {0});

static const struct gpio_dt_spec *lmp91000_select_enable_gpio(void)
{
	if (lmp91000_en_dt.port != NULL && gpio_is_ready_dt(&lmp91000_en_dt))
	{
		return &lmp91000_en_dt;
	}
	if (lmp91000_en.port != NULL && gpio_is_ready_dt(&lmp91000_en))
	{
		return &lmp91000_en;
	}
	return NULL;
}
#if DT_NODE_HAS_PROP(ZEPHYR_USER_NODE, ads1220_drdy_gpios)
static const struct gpio_dt_spec ads1220_drdy =
	GPIO_DT_SPEC_GET(ZEPHYR_USER_NODE, ads1220_drdy_gpios);
#else
static const struct gpio_dt_spec ads1220_drdy = {0};
#endif

#if !DT_NODE_EXISTS(ADS1220_NODE)
#error "ADS1220 devicetree alias 'ads1220' is missing"
#endif

LOG_MODULE_REGISTER(app, LOG_LEVEL_INF);

/*
 * Some NCS/Zephyr combinations used with the SoftDevice Controller expose
 * BT_LE_ADV_OPT_SCANNABLE but not BT_LE_ADV_OPT_CONNECTABLE to the app.
 * In Zephyr, the connectable bit is BIT(0). Provide a fallback so we can
 * start connectable advertising reliably.
 */
#ifndef BT_LE_ADV_OPT_CONNECTABLE
#define BT_LE_ADV_OPT_CONNECTABLE BIT(0)
#endif

static bool s_ble_ready;

static const uint8_t s_sample_svc_uuid128[16] = {
	BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x5678, 0x1234, 0x56789abcdef0)
};
static const uint8_t s_ad_flags[1] = { (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR) };

static const struct bt_data s_adv_ad[] = {
	BT_DATA(BT_DATA_FLAGS, s_ad_flags, sizeof(s_ad_flags)),
	BT_DATA(BT_DATA_UUID128_ALL, s_sample_svc_uuid128, sizeof(s_sample_svc_uuid128)),
	BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME,
		sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};

static const struct bt_le_adv_param s_adv_param = {
	.options = (BT_LE_ADV_OPT_CONNECTABLE | BT_LE_ADV_OPT_SCANNABLE),
	.interval_min = BT_GAP_ADV_FAST_INT_MIN_2,
	.interval_max = BT_GAP_ADV_FAST_INT_MAX_2,
	.peer = NULL,
};

static struct k_work_delayable s_adv_restart_work;

static int ble_adv_start(void);

static void ble_adv_restart_work(struct k_work *work)
{
	ARG_UNUSED(work);

	/* Be defensive: stop first (ignore errors), then start. */
	(void)bt_le_adv_stop();
	int err = ble_adv_start();
	if (err) {
		LOG_WRN("(work) Restart advertising failed (err %d)", err);
		printk("BLE adv restart failed (err %d)\n", err);
		return;
	}
	LOG_INF("(work) Advertising restarted");
	SEGGER_RTT_WriteString(0, "BLE adv restarted\n");
}

static int ble_adv_start(void)
{
	int err = bt_le_adv_start(&s_adv_param, s_adv_ad, ARRAY_SIZE(s_adv_ad), NULL, 0);
	if (err == -EALREADY) {
		return 0;
	}
	return err;
}

static void ble_connected(struct bt_conn *conn, uint8_t err)
{
	ARG_UNUSED(conn);
	if (err) {
		LOG_WRN("BLE connected: err=0x%02x", err);
		return;
	}
	LOG_INF("BLE connected");
}

static void ble_disconnected(struct bt_conn *conn, uint8_t reason)
{
	ARG_UNUSED(conn);
	LOG_INF("BLE disconnected: reason=0x%02x", reason);
	printk("BLE disconnected (reason 0x%02x)\n", reason);

	/*
	 * Connectable advertising stops when a connection is established.
	 * Restart it asynchronously a moment later to avoid controller/host race.
	 */
	(void)k_work_reschedule(&s_adv_restart_work, K_MSEC(250));
}

static struct bt_conn_cb s_ble_conn_callbacks = {
	.connected = ble_connected,
	.disconnected = ble_disconnected,
};

static int ble_start(void)
{
	int err = bt_enable(NULL);
	if (err) {
		LOG_ERR("Bluetooth init failed (err %d)", err);
		return err;
	}

	k_work_init_delayable(&s_adv_restart_work, ble_adv_restart_work);

	(void)ble_sample_service_init();
	bt_conn_cb_register(&s_ble_conn_callbacks);

	err = ble_adv_start();
	if (err) {
		LOG_ERR("Advertising failed to start (err %d)", err);
		return err;
	}
	SEGGER_RTT_WriteString(0, "BLE adv started\n");

	s_ble_ready = true;
	LOG_INF("Bluetooth advertising started");
	return 0;
}

// Add global variables for ADS1220 sample storage
static int32_t g_ads_raw = 0;
static int32_t g_ads_uv = 0;
/* Global temperature in Celsius (updated by 100Hz task) */
volatile float g_ads1220_temperature_c = 0.0f;
/* ADS device pointer used by temperature thread */
static struct ads1220_dev *s_adsdev = NULL;
/* Last RTT/log timestamp (ms) */
static uint64_t g_last_log_ts = 0;

/* Calibration offsets (software zero) */
static int32_t g_ads_raw_offset = 0;
static int32_t g_ads_uv_offset = 0;
/* ==============================
 * 可调参数（调试/优化时修改此处）
 * All tunable parameters grouped here with Chinese comments to ease tuning.
 * 说明：将常用的时间窗、阈值、以及采样节拍放在文件顶部，便于快速调整。
 * ==============================
*/

/* 采样/输出节拍 */
/* 通道采样节拍（毫秒），10ms -> 100Hz */
static const uint32_t APP_CH_TICK_MS = 10;
/* RTT/日志输出间隔（毫秒），默认每 5 秒输出一次 */
static const uint32_t APP_RTT_INTERVAL_MS = 5000;
/* 单次 ADS 读取超时时间（毫秒）——传给读取 API 的超时参数 */
static const uint32_t APP_ADS_READ_TIMEOUT_MS = 100;

/* 稳定性窗口（用于一次性去零检测） */
/* 窗口长度（毫秒）：在该时间内收集样本用于计算峰峰值 */
static const uint32_t APP_STABLE_WINDOW_MS = 500;
/* 需要连续通过的稳定窗口个数，默认 5 个窗口连续合格才触发去零 */
static const int APP_REQUIRED_STABLE_WINDOWS = 5;
/* 每窗口最小样本数，避免样本太少导致误判 */
static const int APP_MIN_SAMPLES_PER_WINDOW = 10;
/* 稳定判定阈值，峰峰值允许范围（微伏）——目标 100 uV */
static const int32_t APP_STABLE_SPAN_UV = 100; /* 100 µV */

/* 一次性去零（软件偏移） */
/* 去零持续时间（毫秒），在此期间对原始样本做平均 */
static const uint32_t APP_ZERO_DURATION_MS = 3000;
/* 去零采样间隔（毫秒），用于在去零期间的采样节拍 */
static const uint32_t APP_ZERO_PERIOD_MS = 10;

/* 启动时温度测量阶段（仅上电一次） */
/* 温度等待稳定的最长超时（毫秒） */
static const uint32_t APP_TEMP_SETTLE_TIMEOUT_MS = 15000;
/* 温度稳定性窗口长度（毫秒） */
static const uint32_t APP_TEMP_WINDOW_MS = 500;
/* 需要连续多少个稳定窗口才认为温度稳定 */
static const int APP_REQUIRED_TEMP_STABLE_WINDOWS = 3;
/* 温度稳定阈值（厘摄氏度，1 = 0.01°C），例如 20 -> 0.20°C 峰峰 */
static const int32_t APP_TEMP_STABLE_SPAN_CENTI_C = 20; /* 0.20 °C */
/* 温度平均持续时间（毫秒） */
static const uint32_t APP_TEMP_AVG_DURATION_MS = 3000;
/* 温度采样周期（毫秒），50ms -> 20Hz */
static const uint32_t APP_TEMP_PERIOD_MS = 50;

/* Post-temperature 恢复（方案2 + 方案3）
 * 在读完内部温度（TS）后，确保回到通道模式并等待 ADC+滤波器稳定。
 * 两种保护措施：固定等待时间 + 丢弃一定数量的转换。
 */
/* 固定等待时间（毫秒），用于让 ADC 滤波器 / 模拟节点恢复 */
static const uint32_t APP_POST_TEMP_SETTLE_MS = 2000;
/* 至少丢弃的转换次数（防止短期暂态影响） */
static const int APP_POST_TEMP_DISCARD_SAMPLES = 50;

/* ADS1220 command bytes (please confirm with datasheet if comm looks wrong) */
#define ADS1220_CMD_RESET 0x06
#define ADS1220_CMD_RREG(reg, n) (0x20u | (((reg) & 0x03u) << 2) | (((n) - 1u) & 0x03u))
#define ADS1220_CMD_WREG(reg, n) (0x40u | (((reg) & 0x03u) << 2) | (((n) - 1u) & 0x03u))
/* Common ADS1220 commands (verify with datasheet if needed) */
#define ADS1220_CMD_START_SYNC 0x08
#define ADS1220_CMD_RDATA 0x10

/* nRF SPIM lowest supported frequency is typically 125 kHz. */

#define ADS1220_SLOW_FREQ_HZ 125000u


static const struct spi_dt_spec ads1220_spi = SPI_DT_SPEC_GET(
	ADS1220_NODE,
	SPI_OP_MODE_MASTER | SPI_WORD_SET(8) | SPI_TRANSFER_MSB | SPI_MODE_CPHA,
	0);

static int ads1220_read_regs_custom(uint8_t start_reg,
									uint8_t *out,
									size_t out_len,
									uint8_t dummy_byte,
									uint32_t freq_hz)
{
	if (out == NULL || out_len == 0 || out_len > 4)
	{
		return -EINVAL;
	}

	struct spi_config cfg = ads1220_spi.config;
	if (freq_hz != 0)
	{
		cfg.frequency = freq_hz;
	}

	uint8_t tx[1 + 4] = {0};
	uint8_t rx[1 + 4] = {0};

	tx[0] = ADS1220_CMD_RREG(start_reg, (uint8_t)out_len);
	for (size_t i = 0; i < out_len; i++)
	{
		tx[1 + i] = dummy_byte;
	}

	struct spi_buf tx_buf = {.buf = tx, .len = 1 + out_len};
	struct spi_buf rx_buf = {.buf = rx, .len = 1 + out_len};
	struct spi_buf_set tx_set = {.buffers = &tx_buf, .count = 1};
	struct spi_buf_set rx_set = {.buffers = &rx_buf, .count = 1};

	int ret = spi_transceive(ads1220_spi.bus, &cfg, &tx_set, &rx_set);
	if (ret != 0)
	{
		return ret;
	}

	for (size_t i = 0; i < out_len; i++)
	{
		out[i] = rx[1 + i];
	}

	return 0;
}

static int ads1220_probe_read_regs(uint8_t start_reg, uint8_t *out, size_t out_len)
{
	return ads1220_read_regs_custom(start_reg, out, out_len, 0x00, 0);
}

static int ads1220_write_regs_custom(uint8_t start_reg,
									 const uint8_t *in,
									 size_t in_len,
									 uint32_t freq_hz)
{
	if (in == NULL || in_len == 0 || in_len > 4)
	{
		return -EINVAL;
	}

	struct spi_config cfg = ads1220_spi.config;
	if (freq_hz != 0)
	{
		cfg.frequency = freq_hz;
	}

	uint8_t tx[1 + 4] = {0};
	tx[0] = ADS1220_CMD_WREG(start_reg, (uint8_t)in_len);
	for (size_t i = 0; i < in_len; i++)
	{
		tx[1 + i] = in[i];
	}

	struct spi_buf tx_buf = {.buf = tx, .len = 1 + in_len};
	struct spi_buf_set tx_set = {.buffers = &tx_buf, .count = 1};

	return spi_write(ads1220_spi.bus, &cfg, &tx_set);
}

static bool ads1220_wait_drdy_low(uint32_t timeout_ms)
{
	if (ads1220_drdy.port == NULL || !gpio_is_ready_dt(&ads1220_drdy))
	{
		return false;
	}

	/* DRDY pulses can be short; poll in 50us steps. */
	uint32_t loops = (timeout_ms * 1000u) / 50u;
	for (uint32_t i = 0; i < loops; i++)
	{
		if (gpio_pin_get_dt(&ads1220_drdy) == 0)
		{
			return true;
		}
		k_busy_wait(50);
	}
	return false;
}

static int ads1220_read_data_once(uint32_t freq_hz, int32_t *out_sample)
{
	if (out_sample == NULL)
	{
		return -EINVAL;
	}

	struct spi_config cfg = ads1220_spi.config;
	if (freq_hz != 0)
	{
		cfg.frequency = freq_hz;
	}

	uint8_t tx[4] = {ADS1220_CMD_RDATA, 0x00, 0x00, 0x00};
	uint8_t rx[4] = {0};
	struct spi_buf txb = {.buf = tx, .len = sizeof(tx)};
	struct spi_buf rxb = {.buf = rx, .len = sizeof(rx)};
	struct spi_buf_set txs = {.buffers = &txb, .count = 1};
	struct spi_buf_set rxs = {.buffers = &rxb, .count = 1};

	int ret = spi_transceive(ads1220_spi.bus, &cfg, &txs, &rxs);
	if (ret != 0)
	{
		return ret;
	}

	uint32_t raw24 = ((uint32_t)rx[1] << 16) | ((uint32_t)rx[2] << 8) | (uint32_t)rx[3];
	int32_t signed32 = (int32_t)raw24;
	if (raw24 & 0x00800000u)
	{
		signed32 |= (int32_t)0xFF000000u;
	}
	*out_sample = signed32;
	return 0;
}

static void dump_regs(const char *tag, const uint8_t regs[4])
{
	printk("%s %02x %02x %02x %02x\n", tag, regs[0], regs[1], regs[2], regs[3]);
	LOG_INF("%s %02x %02x %02x %02x", tag, regs[0], regs[1], regs[2], regs[3]);
}

static bool bytes_all_equal(const uint8_t *buf, size_t len, uint8_t v)
{
	for (size_t i = 0; i < len; i++)
	{
		if (buf[i] != v)
		{
			return false;
		}
	}
	return true;
}

static bool bytes_all_same(const uint8_t *buf, size_t len, uint8_t v)
{
	for (size_t i = 0; i < len; i++)
	{
		if (buf[i] != v)
		{
			return false;
		}
	}
	return true;
}

static void blink_pattern(const struct gpio_dt_spec *led_spec, int blinks, int on_ms, int off_ms)
{
	if (led_spec == NULL || led_spec->port == NULL)
	{
		return;
	}

	for (int i = 0; i < blinks; i++)
	{
		(void)gpio_pin_set_dt(led_spec, 1);
		k_msleep(on_ms);
		(void)gpio_pin_set_dt(led_spec, 0);
		k_msleep(off_ms);
	}
}

static void fail_forever(const struct gpio_dt_spec *led_spec, int code)
{
	/*
	 * Error code via LED:
	 *  1: SPI device not ready
	 *  2: RESET command write failed
	 *  3: RREG transceive failed
	 *  4: RREG readback all 0xFF/0x00
	 */
	while (1)
	{
		/* Keep emitting something so late-attaching RTT viewers still see it. */
		char msg[48];
		snprintk(msg, sizeof(msg), "FAIL code=%d\n", code);
		SEGGER_RTT_WriteString(0, msg);
		printk("FAIL code=%d\n", code);
		blink_pattern(led_spec, code, 120, 120);
		k_msleep(700);
	}
}

static int ads1220_smoke_test(void)
{
	printk("ADS1220 smoke test start\n");
	LOG_INF("ADS1220 smoke test start");

	/*
	 * Electrical sanity check (software-only): sample raw GPIO levels with pull-ups.
	 * This helps detect "MISO stuck low" or "wrong pin" without instruments.
	 */
	{
		const struct device *gpio0 = DEVICE_DT_GET(DT_NODELABEL(gpio0));
		if (device_is_ready(gpio0))
		{
			(void)gpio_pin_configure(gpio0, 16, GPIO_INPUT | GPIO_PULL_UP);
			(void)gpio_pin_configure(gpio0, 20, GPIO_INPUT | GPIO_PULL_UP);
			int p16 = gpio_pin_get(gpio0, 16);
			int p20 = gpio_pin_get(gpio0, 20);
			printk("GPIO probe: P0.16=%d P0.20=%d (pull-up)\n", p16, p20);
			LOG_INF("GPIO probe: P0.16=%d P0.20=%d (pull-up)", p16, p20);
		}
	}

	/* Dedicated DRDY pin (active-low). */
	if (ads1220_drdy.port != NULL && gpio_is_ready_dt(&ads1220_drdy))
	{
		(void)gpio_pin_configure_dt(&ads1220_drdy, GPIO_INPUT | GPIO_PULL_UP);
		int drdy = gpio_pin_get_dt(&ads1220_drdy);
		printk("ADS1220 DRDY=%d (active-low)\n", drdy);
		LOG_INF("ADS1220 DRDY=%d (active-low)", drdy);
	}

	if (!spi_is_ready_dt(&ads1220_spi))
	{
		printk("ADS1220 SPI not ready\n");
		LOG_ERR("ADS1220 SPI device not ready");
		return 1;
	}

	/* DRDY is separate from SPI MISO on this board. */

	/* RESET */
	{
		uint8_t cmd = ADS1220_CMD_RESET;
		struct spi_buf tx_buf = {.buf = &cmd, .len = 1};
		struct spi_buf_set tx_set = {.buffers = &tx_buf, .count = 1};

		int ret = spi_write_dt(&ads1220_spi, &tx_set);
		if (ret != 0)
		{
			printk("ADS1220 RESET failed: %d\n", ret);
			LOG_ERR("ADS1220 RESET failed: %d", ret);
			return 2;
		}
	}

	/* Give ADS1220 some time after reset */
	k_msleep(10);

	/*
	 * Datasheet note: after power-up/reset, in default single-shot mode,
	 * the device performs a conversion and DRDY should pulse low when ready.
	 * Without instruments we just poll for a low within a timeout.
	 */
	if (ads1220_drdy.port != NULL && gpio_is_ready_dt(&ads1220_drdy))
	{
		bool saw_low = false;
		for (int i = 0; i < 200; i++)
		{
			int v = gpio_pin_get_dt(&ads1220_drdy);
			if (v == 0)
			{
				saw_low = true;
				break;
			}
			k_msleep(1);
		}
		printk("ADS1220 DRDY saw_low=%d\n", saw_low ? 1 : 0);
		LOG_INF("ADS1220 DRDY saw_low=%d", saw_low ? 1 : 0);
		if (!saw_low)
		{
			printk("HINT: DRDY never went low after RESET (timeout)\n");
			LOG_ERR("HINT: DRDY never went low after RESET (timeout)");
		}
	}

	uint8_t regs[4] = {0};
	int ret = ads1220_probe_read_regs(0, regs, sizeof(regs));
	if (ret != 0)
	{
		printk("ADS1220 RREG failed: %d\n", ret);
		LOG_ERR("ADS1220 RREG failed: %d", ret);
		return 3;
	}

	dump_regs("ADS1220 RREG @dtfreq dummy00:", regs);

	/*
	 * Sanity sweep: try all SPI modes at slow speed and show the raw bytes.
	 * If exactly one mode gives non-trivial bytes, mode/polarity is likely wrong.
	 */
	{
		uint8_t cmd = ADS1220_CMD_RREG(0, 4);
		for (int mode = 0; mode < 4; mode++)
		{
			uint8_t rx[5] = {0};
			uint8_t tx[5] = {cmd, 0x00, 0x00, 0x00, 0x00};
			struct spi_buf txb = {.buf = tx, .len = sizeof(tx)};
			struct spi_buf_set txs = {.buffers = &txb, .count = 1};
			struct spi_buf rxb = {.buf = rx, .len = sizeof(rx)};
			struct spi_buf_set rxs = {.buffers = &rxb, .count = 1};

			struct spi_config cfg = ads1220_spi.config;
			cfg.frequency = ADS1220_SLOW_FREQ_HZ;
			cfg.operation &= ~(SPI_MODE_CPOL | SPI_MODE_CPHA);
			if (mode & 0x01)
			{
				cfg.operation |= SPI_MODE_CPHA;
			}
			if (mode & 0x02)
			{
				cfg.operation |= SPI_MODE_CPOL;
			}

			int sret = spi_transceive(ads1220_spi.bus, &cfg, &txs, &rxs);
			if (sret == 0)
			{
				printk("ADS1220 RREG mode%d @%ukHz: %02x %02x %02x %02x\n",
					   mode,
					   (unsigned)(ADS1220_SLOW_FREQ_HZ / 1000u),
					   rx[1],
					   rx[2],
					   rx[3],
					   rx[4]);
				LOG_INF("ADS1220 RREG mode%d @%ukHz: %02x %02x %02x %02x",
						mode,
						(unsigned)(ADS1220_SLOW_FREQ_HZ / 1000u),
						rx[1],
						rx[2],
						rx[3],
						rx[4]);
			}
			else
			{
				printk("ADS1220 RREG mode%d @%ukHz failed: %d\n",
					   mode,
					   (unsigned)(ADS1220_SLOW_FREQ_HZ / 1000u),
					   sret);
				LOG_ERR("ADS1220 RREG mode%d @%ukHz failed: %d",
						mode,
						(unsigned)(ADS1220_SLOW_FREQ_HZ / 1000u),
						sret);
			}
		}
	}

	/*
	 * Datasheet note: default configuration registers may legitimately be 0x00.
	 * So treat all-0 as "inconclusive" and run a write-then-readback test.
	 * All-0xFF is still a strong sign of broken comms/floating MISO.
	 */
	if (bytes_all_same(regs, sizeof(regs), 0xFF))
	{
		/* Strong diagnostic #1: lower SPI frequency */
		uint8_t regs_100k[4] = {0};
		int ret2 = ads1220_read_regs_custom(0, regs_100k, sizeof(regs_100k), 0x00, ADS1220_SLOW_FREQ_HZ);
		if (ret2 == 0)
		{
			dump_regs("ADS1220 RREG @slow dummy00:", regs_100k);
		}
		else
		{
			printk("ADS1220 RREG @slow failed: %d\n", ret2);
			LOG_ERR("ADS1220 RREG @slow failed: %d", ret2);
		}

		/* Strong diagnostic #2: change dummy bytes to 0xFF */
		uint8_t regs_ff[4] = {0};
		int ret3 = ads1220_read_regs_custom(0, regs_ff, sizeof(regs_ff), 0xFF, 0);
		if (ret3 == 0)
		{
			dump_regs("ADS1220 RREG @dtfreq dummyFF:", regs_ff);
		}
		else
		{
			printk("ADS1220 RREG dummyFF failed: %d\n", ret3);
			LOG_ERR("ADS1220 RREG dummyFF failed: %d", ret3);
		}

		/*
		 * Interpretation hints:
		 *  - Always 00 00 00 00 (both speeds, both dummies): MISO likely held low / chip unpowered.
		 *  - dummyFF readback becomes FF FF FF FF: MISO likely tied to MOSI or floating with pull-ups.
		 *  - 100kHz returns non-trivial bytes while dtfreq fails: signal integrity / too-fast SCK.
		 */
		if (bytes_all_equal(regs_ff, 4, 0xFF))
		{
			printk("HINT: readback all FF w/ dummyFF\n");
			LOG_ERR("HINT: readback all FF with dummyFF");
		}
		else if (ret2 == 0 && !(bytes_all_same(regs_100k, 4, 0x00) || bytes_all_same(regs_100k, 4, 0xFF)))
		{
			printk("HINT: 100kHz better; lower spi-max-frequency\n");
			LOG_ERR("HINT: 100kHz looks better than dtfreq");
		}

		printk("ADS1220 readback invalid (all 0x%02x)\n", regs[0]);
		LOG_ERR("ADS1220 readback looks invalid (all 0x%02x)", regs[0]);
		return 4;
	}

	/* If all-0, verify comms by doing a minimal write-then-readback on reg0. */
	if (bytes_all_same(regs, sizeof(regs), 0x00))
	{
		printk("INFO: regs all 00 can be default; doing WREG/RREG check\n");
		LOG_INF("INFO: regs all 00 can be default; doing WREG/RREG check");

		uint8_t orig0 = regs[0];
		uint8_t new0 = (uint8_t)(orig0 ^ 0x01u);
		int wret = ads1220_write_regs_custom(0, &new0, 1, ADS1220_SLOW_FREQ_HZ);
		{
			char msg[80];
			snprintk(msg, sizeof(msg), "ADS1220 WREG reg0 wrote=%02x wret=%d\n", new0, wret);
		}
		if (wret != 0)
		{
			printk("ADS1220 WREG reg0 failed: %d\n", wret);
			LOG_ERR("ADS1220 WREG reg0 failed: %d", wret);
			k_msleep(50);
			return 4;
		}
		k_msleep(2);

		uint8_t rd0[1] = {0};
		int rret = ads1220_read_regs_custom(0, rd0, 1, 0x00, ADS1220_SLOW_FREQ_HZ);
		{
			char msg[96];
			snprintk(msg,
					 sizeof(msg),
					 "ADS1220 RREG reg0 after WREG rret=%d read=%02x\n",
					 rret,
					 rd0[0]);
		}
		if (rret != 0)
		{
			printk("ADS1220 RREG reg0 (post-WREG) failed: %d\n", rret);
			LOG_ERR("ADS1220 RREG reg0 (post-WREG) failed: %d", rret);
			k_msleep(50);
			return 4;
		}
		printk("ADS1220 reg0 orig=%02x wrote=%02x read=%02x\n", orig0, new0, rd0[0]);
		LOG_INF("ADS1220 reg0 orig=%02x wrote=%02x read=%02x", orig0, new0, rd0[0]);

		/* Restore defaults via RESET to avoid leaving device configured. */
		{
			uint8_t cmd = ADS1220_CMD_RESET;
			struct spi_buf txb = {.buf = &cmd, .len = 1};
			struct spi_buf_set txs = {.buffers = &txb, .count = 1};
			(void)spi_write_dt(&ads1220_spi, &txs);
		}
		k_msleep(10);

		if (rd0[0] != new0)
		{
			printk("HINT: WREG did not change readback; comm still suspect\n");
			LOG_ERR("HINT: WREG did not change readback; comm still suspect");
			k_msleep(50);
			return 4;
		}

		printk("ADS1220 WREG/RREG check OK\n");
		LOG_INF("ADS1220 WREG/RREG check OK");
		/* Fall through to conversion read test. */
	}

	/*
	 * Conversion smoke test (default config): trigger a new conversion and read one sample.
	 * This validates more than just register I/O.
	 */
	{
		uint8_t cmd = ADS1220_CMD_START_SYNC;
		struct spi_buf txb = {.buf = &cmd, .len = 1};
		struct spi_buf_set txs = {.buffers = &txb, .count = 1};
		(void)spi_write_dt(&ads1220_spi, &txs);
	}

	bool drdy2 = ads1220_wait_drdy_low(200);
	printk("ADS1220 DRDY after START saw_low=%d\n", drdy2 ? 1 : 0);
	LOG_INF("ADS1220 DRDY after START saw_low=%d", drdy2 ? 1 : 0);

	int32_t sample = 0;
	int dret = ads1220_read_data_once(ADS1220_SLOW_FREQ_HZ, &sample);
	if (dret != 0)
	{
		printk("ADS1220 RDATA failed: %d\n", dret);
		LOG_ERR("ADS1220 RDATA failed: %d", dret);
		return 5;
	}
	printk("ADS1220 RDATA sample=%ld\n", (long)sample);
	LOG_INF("ADS1220 RDATA sample=%ld", (long)sample);

	printk("ADS1220 smoke test OK\n");
	LOG_INF("ADS1220 smoke test OK");
	return 0;
}

static void i2c_scan_and_probe_basic(const struct device *i2c)
{
	int found = 0;
	printk("I2C scan start\n");
	LOG_INF("I2C scan start");

	for (uint8_t addr = 0x03; addr <= 0x77; addr++)
	{
		/*
		 * Probe with a zero-length write. This is commonly supported by Zephyr
		 * I2C drivers and avoids sending arbitrary bytes to unknown devices.
		 */
		int ret = i2c_write(i2c, NULL, 0, addr);
		if (ret == 0)
		{
			found++;
			printk("I2C device @0x%02x\n", addr);
			LOG_INF("I2C device @0x%02x", addr);
		}
	}

	printk("I2C scan done (found=%d)\n", found);
	LOG_INF("I2C scan done (found=%d)", found);
}


static void lmp91000_log_dt_config(void)
{
	const struct lmp91000_regs_config cfg = LMP91000_REGS_CONFIG_FROM_DT(LMP91000_NODE);
	printk("LMP91000 DT cfg: TIACN=0x%02x REFCN=0x%02x MODECN=0x%02x\n", cfg.tiacn, cfg.refcn, cfg.modecn);
	LOG_INF("LMP91000 DT cfg: TIACN=0x%02x REFCN=0x%02x MODECN=0x%02x", cfg.tiacn, cfg.refcn, cfg.modecn);
}

static void startup_simultaneous_blink(const struct gpio_dt_spec *a, const struct gpio_dt_spec *b, int cycles, int ms)
{
	if (a == NULL || a->port == NULL || b == NULL || b->port == NULL)
	{
		return;
	}

	for (int i = 0; i < cycles; i++)
	{
		(void)gpio_pin_set_dt(a, 1);
		(void)gpio_pin_set_dt(b, 1);
		k_msleep(ms);
		(void)gpio_pin_set_dt(a, 0);
		(void)gpio_pin_set_dt(b, 0);
		k_msleep(ms);
	}
}

static void afe_i2c_bringup(void)
{
	printk("AFE(LMP91000) bring-up start (addr=0x%02x)\n", lmp91000_i2c.addr);
	LOG_INF("AFE(LMP91000) bring-up start (addr=0x%02x)", lmp91000_i2c.addr);

	if (!device_is_ready(lmp91000_i2c.bus))
	{
		printk("I2C bus not ready\n");
		LOG_ERR("I2C bus not ready");
		return;
	}

	/* Optional bus scan to confirm the address wiring. */
	i2c_scan_and_probe_basic(lmp91000_i2c.bus);

	struct lmp91000_dev *dev = NULL;
	const struct gpio_dt_spec *en = lmp91000_select_enable_gpio();
	struct lmp91000_config cfg = {
		.i2c = &lmp91000_i2c,
		.enable = en,
		.int_gpio = NULL,
	};

	int iret = lmp91000_lib_init(&dev, &cfg);
	if (iret != 0)
	{
		printk("LMP91000 init failed: %d\n", iret);
		LOG_ERR("LMP91000 init failed: %d", iret);
		return;
	}

	lmp91000_log_dt_config();
	lmp91000_lib_dump_regs(dev, "LMP91000 regs (before cfg)");
	const struct lmp91000_regs_config rcfg = LMP91000_REGS_CONFIG_FROM_DT(LMP91000_NODE);
	(void)lmp91000_lib_apply_config(dev, &rcfg, true);
	lmp91000_lib_dump_regs(dev, "LMP91000 regs (after cfg)");
}

/*
 * A build error on this line means your board is unsupported.
 * See the sample documentation for information on how to fix this.
 */
static const struct gpio_dt_spec led = GPIO_DT_SPEC_GET(LED0_NODE, gpios);
static const struct gpio_dt_spec led1 = GPIO_DT_SPEC_GET_OR(LED1_NODE, gpios, {0});

int main(void)
{
	int ret;
	/* Keep optional debug helpers referenced so they don't trigger -Wunused-function.
	 * This block is never executed.
	 */
	if (0)
	{
		afe_i2c_bringup();
		(void)ads1220_smoke_test();
		fail_forever(&led, 0);
	}

	/*
	 * RTT sanity probe: should show up even if Zephyr console/log isn't working.
	 * Try both channel 0 and 1 so we can diagnose viewer channel selection.
	 */
	/* no boot RTT banner to avoid duplicate viewers */
	/* Short boot pause (no busy RTT loop) */
	k_msleep(200);

	/* Give the debugger a chance to attach after reset/power-up. */
	k_msleep(2000);

	if (!gpio_is_ready_dt(&led))
	{
		while (1)
		{
			k_msleep(1000);
		}
	}

	ret = gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE);
	if (ret < 0)
	{
		while (1)
		{
			k_msleep(1000);
		}
	}

	if (led1.port != NULL && gpio_is_ready_dt(&led1))
	{
		(void)gpio_pin_configure_dt(&led1, GPIO_OUTPUT_INACTIVE);
	}

	/* Startup simultaneous blink to indicate detection starting */
	startup_simultaneous_blink(&led, &led1, 3, 200);

	/* Bring up BLE early so a central can connect during bring-up. */
	(void)ble_start();

	/* Quick health checks: ADS1220 (SPI) and LMP91000 (I2C). */
	bool ads_ok = false;
	bool lmp_ok = false;

	/* ADS1220: quick probe — check SPI ready and DRDY line if present */
	if (spi_is_ready_dt(&ads1220_spi))
	{
		ads_ok = true;
		if (ads1220_drdy.port != NULL && gpio_is_ready_dt(&ads1220_drdy))
		{
			(void)gpio_pin_configure_dt(&ads1220_drdy, GPIO_INPUT | GPIO_PULL_UP);
			int d = gpio_pin_get_dt(&ads1220_drdy);
			/* treat non-error read as OK; DRDY active-low may be 1 until conversion */
			if (d < 0)
			{
				ads_ok = false;
			}
		}
	}

	/* LMP91000: init + apply DT config (friend profile encoded in DTS) */
	if (device_is_ready(lmp91000_i2c.bus))
	{
		struct lmp91000_dev *lmpdev = NULL;
		const struct gpio_dt_spec *en = lmp91000_select_enable_gpio();
		struct lmp91000_config cfg = {
			.i2c = &lmp91000_i2c,
			.enable = en,
			.int_gpio = NULL,
		};
		int lret = lmp91000_lib_init(&lmpdev, &cfg);
		if (lret == 0 && lmpdev != NULL)
		{
			lmp91000_log_dt_config();
			const struct lmp91000_regs_config rcfg = LMP91000_REGS_CONFIG_FROM_DT(LMP91000_NODE);
			int cret = lmp91000_lib_apply_config(lmpdev, &rcfg, true);
			if (cret == 0)
			{
				uint8_t s = 0;
				if (lmp91000_lib_read_status(lmpdev, &s) == 0)
				{
					lmp_ok = true;
				}
			}
		}
	}

	/* Only two concise debug lines as requested: print to console and RTT ch0 */
	/* single RTT write with both status lines to avoid duplication */
	char combined[96];
	snprintk(combined, sizeof(combined), "ADS1220 %s\nLMP91000 %s\n", ads_ok ? "OK" : "FAIL", lmp_ok ? "OK" : "FAIL");
	SEGGER_RTT_WriteString(0, combined);

	/* If ADS1220 probe succeeded, initialize our lightweight ADS1220 library
	 * and perform calibration + periodic sampling. This uses the DT alias
	 * 'ads1220' and the zephyr,user ads1220-drdy-gpios we already declared.
	 */
	if (ads_ok)
	{
		struct ads1220_dev *adsdev = NULL;
		struct ads1220_config acfg = {0};
		static const struct spi_dt_spec ads_spi = SPI_DT_SPEC_GET(ADS1220_NODE,
																  SPI_OP_MODE_MASTER | SPI_WORD_SET(8) | SPI_TRANSFER_MSB | SPI_MODE_CPHA, 0);
		acfg.spi = &ads_spi;
		acfg.drdy = &ads1220_drdy;
		/* External VREF on this board is 2.5 V */
		acfg.vref_uv = 2500000u;
		int ainit = ads1220_lib_init(&adsdev, &acfg);
		if (ainit == 0 && adsdev != NULL)
		{
			LOG_INF("ADS1220 library initialized and calibrated (VREF=2.5V)");
			/* print offset info was already logged by ads1220_calibrate */
			/* Store adsdev pointer in a file-scope variable for use in main loop */
			s_adsdev = adsdev;

			/* Power-on settle: wait 2 seconds before starting calibration sampling */
			k_msleep(2000);

			/* Phase 1: temperature measurement first (stable -> average -> output once).
			 * After this phase we will NOT read temperature again to avoid TS switching
			 * disturbing the channel measurements.
			 */
			{
				LOG_INF("Temp phase: waiting for stability");
				uint64_t deadline = k_uptime_get() + APP_TEMP_SETTLE_TIMEOUT_MS;
				uint64_t window_start = k_uptime_get();
				int stable_windows = 0;
				int got = 0;
				int32_t min_cc = INT32_MAX;
				int32_t max_cc = INT32_MIN;
				float last_temp = 0.0f;

				while (k_uptime_get() < deadline && stable_windows < APP_REQUIRED_TEMP_STABLE_WINDOWS)
				{
					float t = 0.0f;
					if (ads1220_read_temp_c(s_adsdev, &t) == 0)
					{
						last_temp = t;
						int32_t cc = (int32_t)(t * 100.0f);
						if (cc < min_cc)
						{
							min_cc = cc;
						}
						if (cc > max_cc)
						{
							max_cc = cc;
						}
						got++;
					}
					k_msleep(APP_TEMP_PERIOD_MS);

					uint64_t now = k_uptime_get();
					if ((now - window_start) >= APP_TEMP_WINDOW_MS)
					{
						if (got > 0 && (max_cc - min_cc) <= APP_TEMP_STABLE_SPAN_CENTI_C)
						{
							stable_windows++;
						}
						else
						{
							stable_windows = 0;
						}

						window_start = now;
						got = 0;
						min_cc = INT32_MAX;
						max_cc = INT32_MIN;
					}
				}

				if (stable_windows >= APP_REQUIRED_TEMP_STABLE_WINDOWS)
				{
					LOG_INF("Temp stabilized; averaging");
				}
				else
				{
					LOG_WRN("Temp not stable before timeout; averaging anyway");
				}

				/* Average temperature for a fixed duration */
				{
					uint64_t end = k_uptime_get() + APP_TEMP_AVG_DURATION_MS;
					double sum = 0.0;
					int cnt = 0;
					while (k_uptime_get() < end)
					{
						float t = 0.0f;
						if (ads1220_read_temp_c(s_adsdev, &t) == 0)
						{
							sum += (double)t;
							cnt++;
							last_temp = t;
						}
						k_msleep(APP_TEMP_PERIOD_MS);
					}

					if (cnt > 0)
					{
						g_ads1220_temperature_c = (float)(sum / (double)cnt);
					}
					else
					{
						g_ads1220_temperature_c = last_temp;
					}

					int32_t temp_centi_c = (int32_t)(g_ads1220_temperature_c * 100.0f);
					LOG_INF("ADS temp_centiC=%d", temp_centi_c);
					char rtt_buf[96];
					snprintk(rtt_buf, sizeof(rtt_buf), "ADS temp_centiC=%d\n", temp_centi_c);
					SEGGER_RTT_WriteString(0, rtt_buf);
				}
			}

			/* Scheme 2 + Scheme 3:
			 *  - Force channel mode (TS=0)
			 *  - RESET + re-write channel config + re-calibrate internal offset
			 *  - Discard conversions for a short settling period
			 */
			{
				LOG_INF("Post-temp: reset/reconfigure channel + settle");

				/* Ensure TS is off (paranoia: temp routine restores it, but keep deterministic). */
				(void)ads1220_enable_temperature(s_adsdev, false);

				/* Soft reset the ADS1220, then restore our channel config. */
				(void)ads1220_lib_reset(s_adsdev);
				k_msleep(5);

				/* Match ads1220_lib_init() defaults: MUX=AIN0/AVSS, gain=1, DR=175SPS, MODE=Turbo, CM=continuous */
				uint8_t reg0 = ((0x08u << ADS1220_REG0_MUX_SHIFT) & ADS1220_REG0_MUX_MASK) |
						((ADS1220_DEFAULT_GAIN << ADS1220_REG0_GAIN_SHIFT) & ADS1220_REG0_GAIN_MASK);
				uint8_t reg1 = ((ADS1220_DEFAULT_DR_INDEX << ADS1220_REG1_DR_SHIFT) & ADS1220_REG1_DR_MASK) |
						((ADS1220_DEFAULT_MODE << ADS1220_REG1_MODE_SHIFT) & ADS1220_REG1_MODE_MASK);
				reg1 |= ADS1220_REG1_CM;
				uint8_t regs[2] = {reg0, reg1};
				(void)ads1220_lib_write_regs(s_adsdev, ADS1220_REG0_ADDR, regs, 2);

				/* NOTE: Do not re-run offset calibration here. With the AFE enabled, the
				 * channel can be biased (non-zero), which would make the library learn a
				 * large offset_code and flatten subsequent samples to ~0 uV.
				 * We rely on the existing one-time zeroing step later instead.
				 */

				/* Discard conversions until settle time elapses and we have enough samples. */
				uint64_t settle_end = k_uptime_get() + APP_POST_TEMP_SETTLE_MS;
				int discarded = 0;
				while (k_uptime_get() < settle_end || discarded < APP_POST_TEMP_DISCARD_SAMPLES)
				{
					int32_t d_raw = 0;
					int32_t d_uv = 0;
					(void)ads1220_lib_read_sample(s_adsdev, &d_raw, &d_uv, K_MSEC(APP_ADS_READ_TIMEOUT_MS));
					discarded++;
					k_msleep(APP_CH_TICK_MS);
				}

				LOG_INF("Post-temp settle done: discarded=%d", discarded);
			}

			/* Phase 2: channel mode. Detect stable window -> do one-time zeroing. */
			g_ads_raw_offset = 0;
			g_ads_uv_offset = 0;
			LOG_INF("Channel phase: will zero once input is stable");

			/* Phase 3: continuous ~100Hz channel sampling, RTT every 5 seconds. */
			{
				g_last_log_ts = k_uptime_get();
				bool zeroed = false;
				/* Stability detection (channel samples only, time-based window) */
				int stable_windows = 0;
				uint64_t window_start_ts = k_uptime_get();
				int window_got = 0;
				int32_t window_min_uv = INT32_MAX;
				int32_t window_max_uv = INT32_MIN;
				uint64_t next_tick = k_uptime_get();

				while (1)
				{
					/* Channel sample */
					int32_t tmp_raw = 0;
					int32_t tmp_uv = 0;
					int rc = ads1220_lib_read_sample(s_adsdev, &tmp_raw, &tmp_uv, K_MSEC(APP_ADS_READ_TIMEOUT_MS));
					if (rc == 0)
					{
						g_ads_raw = tmp_raw;
						g_ads_uv = tmp_uv;

						if (!zeroed)
						{
							if (tmp_uv < window_min_uv)
							{
								window_min_uv = tmp_uv;
							}
							if (tmp_uv > window_max_uv)
							{
								window_max_uv = tmp_uv;
							}
							window_got++;
						}
					}
					else
					{
						LOG_DBG("ads read failed: %d", rc);
					}

					/* Stable-window check and one-time zeroing */
					if (!zeroed)
					{
						uint64_t now2 = k_uptime_get();
						if ((now2 - window_start_ts) >= APP_STABLE_WINDOW_MS)
						{
							if (window_got >= APP_MIN_SAMPLES_PER_WINDOW)
							{
								int32_t span = window_max_uv - window_min_uv;
								if (span <= APP_STABLE_SPAN_UV)
								{
									stable_windows++;
									LOG_INF("Stable window ok: got=%d span_uv=%d stable=%d/%d",
											window_got,
											span,
											stable_windows,
											APP_REQUIRED_STABLE_WINDOWS);
								}
								else
								{
									stable_windows = 0;
									LOG_INF("Stable window fail: got=%d span_uv=%d (reset)", window_got, span);
								}
							}
							else
							{
								stable_windows = 0;
								LOG_INF("Stable window insufficient samples: got=%d (need>=%d)", window_got, APP_MIN_SAMPLES_PER_WINDOW);
							}

							window_start_ts = now2;
							window_got = 0;
							window_min_uv = INT32_MAX;
							window_max_uv = INT32_MIN;

							if (stable_windows >= APP_REQUIRED_STABLE_WINDOWS)
							{
								LOG_INF("Input stabilized; performing one-time zeroing");
								uint64_t calib_end = k_uptime_get() + APP_ZERO_DURATION_MS;
								int64_t sum_raw = 0;
								int64_t sum_uv = 0;
								int64_t count = 0;

								while (k_uptime_get() < calib_end)
								{
									int32_t z_raw = 0;
									int32_t z_uv = 0;
									int zrc = ads1220_lib_read_sample(s_adsdev, &z_raw, &z_uv, K_MSEC(APP_ADS_READ_TIMEOUT_MS));
									if (zrc == 0)
									{
										sum_raw += z_raw;
										sum_uv += z_uv;
										count++;
									}
									k_msleep(APP_ZERO_PERIOD_MS);
								}

								if (count > 0)
								{
									g_ads_raw_offset = (int32_t)(sum_raw / count);
									g_ads_uv_offset = (int32_t)(sum_uv / count);
									LOG_INF("Zeroing done: raw_offset=%d uv_offset=%d (samples=%lld)",
											g_ads_raw_offset,
											g_ads_uv_offset,
											count);
								}
								else
								{
									LOG_WRN("Zeroing collected no samples; leaving offsets unchanged");
								}

								zeroed = true;
								stable_windows = 0;
							}
						}
					}

					/* RTT/log only every rtt_interval_ms (use offset-corrected values) */
					uint64_t now = k_uptime_get();
					if (zeroed && (now - g_last_log_ts >= APP_RTT_INTERVAL_MS))
					{
						g_last_log_ts = now;
						int32_t adj_raw = g_ads_raw - g_ads_raw_offset;
						int32_t adj_uv = g_ads_uv - g_ads_uv_offset;
						int32_t temp_centi_c = (int32_t)(g_ads1220_temperature_c * 100.0f);

						if (s_ble_ready)
						{
							struct makesense_sample_packet pkt = {
								.uptime_ms = (uint32_t)now,
								.adj_raw = adj_raw,
								.adj_uv = adj_uv,
								.temp_centi_c = (int16_t)temp_centi_c,
								.flags = 0x0001u,
							};
							(void)ble_sample_notify(&pkt);
						}

						/* Send only via RTT to avoid duplicate LOG backend output */
						char rtt_buf[128];
						snprintk(rtt_buf, sizeof(rtt_buf), "ADS sample raw=%d uv=%d temp_centiC=%d\n", adj_raw, adj_uv, temp_centi_c);
						SEGGER_RTT_WriteString(0, rtt_buf);
					}

					/* Best-effort 100Hz pacing */
					next_tick += APP_CH_TICK_MS;
					int32_t sleep_ms = (int32_t)(next_tick - k_uptime_get());
					if (sleep_ms > 0)
					{
						k_msleep((uint32_t)sleep_ms);
					}
					else
					{
						/* behind schedule; don't sleep */
						next_tick = k_uptime_get();
					}
				}
			}
		}
		else
		{
			LOG_WRN("ads1220_init failed: %d - sampling disabled", ainit);
			/* Do not enter sampling loop when initialization/calibration failed */
		}
	}

	/* Blink only failing-device LEDs: OK => LED off, FAIL => blink 500 ms */
	bool led_blink_state = false;
	bool led1_blink_state = false;
	while (1)
	{
		if (!ads_ok)
		{
			led_blink_state = !led_blink_state;
			(void)gpio_pin_set_dt(&led, led_blink_state ? 1 : 0);
		}
		else
		{
			(void)gpio_pin_set_dt(&led, 0);
		}

		if (led1.port != NULL)
		{
			if (!lmp_ok)
			{
				led1_blink_state = !led1_blink_state;
				(void)gpio_pin_set_dt(&led1, led1_blink_state ? 1 : 0);
			}
			else
			{
				(void)gpio_pin_set_dt(&led1, 0);
			}
		}

		k_msleep(500);
	}
	return 0;
}
