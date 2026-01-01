/* Lightweight ADS1220 driver implementation (skeleton) */
#include <ads1220.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/sys/util.h>
#include <zephyr/kernel.h>
#include <string.h>

LOG_MODULE_REGISTER(ads1220, LOG_LEVEL_INF);

struct ads1220_dev
{
    const struct spi_dt_spec *spi;
    const struct gpio_dt_spec *drdy;
    const struct gpio_dt_spec *cs;
    const struct gpio_dt_spec *reset;
    uint32_t vref_uv;
    int32_t offset_code;
    struct k_sem drdy_sem;
    struct gpio_callback drdy_cb;
};

/* Single static instance to avoid dependency on kernel heap (k_malloc)
 * The project doesn't enable/support heap allocation in this build, so
 * use a static instance and guard against multiple inits.
 */
static struct ads1220_dev ads1220_static_dev;
static bool ads1220_static_in_use = false;

static void drdy_callback(const struct device *gpiodev, struct gpio_callback *cb, uint32_t pins)
{
    struct ads1220_dev *drv = CONTAINER_OF(cb, struct ads1220_dev, drdy_cb);
    ARG_UNUSED(gpiodev);
    ARG_UNUSED(pins);
    k_sem_give(&drv->drdy_sem);
}

int ads1220_lib_init(struct ads1220_dev **out_dev, const struct ads1220_config *cfg)
{
    if (!out_dev || !cfg || !cfg->spi)
    {
        return -EINVAL;
    }

    if (ads1220_static_in_use)
    {
        return -EBUSY;
    }
    struct ads1220_dev *dev = &ads1220_static_dev;
    memset(dev, 0, sizeof(*dev));
    ads1220_static_in_use = true;

    dev->spi = cfg->spi;
    dev->drdy = cfg->drdy;
    dev->cs = cfg->cs;
    dev->reset = cfg->reset;
    dev->vref_uv = cfg->vref_uv ? cfg->vref_uv : ADS1220_DEFAULT_VREF_UV;
    dev->offset_code = 0;
    k_sem_init(&dev->drdy_sem, 0, 1);
    /* DRDY handling: polling-only for robustness.
     * Some board/DT setups can produce unstable IRQ behavior; polling is simpler
     * and avoids hard-to-debug CPU exceptions around ISR return.
     */
    if (dev->drdy && gpio_is_ready_dt(dev->drdy))
    {
        (void)gpio_pin_configure_dt(dev->drdy, GPIO_INPUT | GPIO_PULL_UP);
        (void)gpio_pin_interrupt_configure_dt(dev->drdy, GPIO_INT_DISABLE);
    }

    /* Soft reset */
    ads1220_lib_reset(dev);

    /* Write default registers (simplified) */
    uint8_t reg0 = ((0x00 << ADS1220_REG0_MUX_SHIFT) & ADS1220_REG0_MUX_MASK) |
                   ((ADS1220_DEFAULT_GAIN << ADS1220_REG0_GAIN_SHIFT) & ADS1220_REG0_GAIN_MASK);
    uint8_t reg1 = ((ADS1220_DEFAULT_DR_INDEX << ADS1220_REG1_DR_SHIFT) & ADS1220_REG1_DR_MASK) |
                   ((ADS1220_DEFAULT_MODE << ADS1220_REG1_MODE_SHIFT) & ADS1220_REG1_MODE_MASK);
#if (ADS1220_DEFAULT_CM)
    reg1 |= ADS1220_REG1_CM;
#endif
    uint8_t regs[2] = {reg0, reg1};

    int rc = ads1220_lib_write_regs(dev, ADS1220_REG0_ADDR, regs, 2);
    if (rc)
    {
        LOG_WRN("failed to write default regs: %d", rc);
    }

    /* Calibrate */
    rc = ads1220_lib_calibrate(dev, ADS1220_DEFAULT_CAL_SAMPLES);
    if (rc)
    {
        LOG_WRN("calibration failed: %d", rc);
        /* cleanup any registered callback and mark static instance free */
        if (dev->drdy && device_is_ready(dev->drdy->port))
        {
            gpio_pin_interrupt_configure_dt(dev->drdy, GPIO_INT_DISABLE);
            gpio_remove_callback(dev->drdy->port, &dev->drdy_cb);
        }
        ads1220_static_in_use = false;
        return rc;
    }

    *out_dev = dev;
    return 0;
}

int ads1220_lib_reset(struct ads1220_dev *dev)
{
    uint8_t cmd = ADS1220_CMD_RESET;
    const struct spi_buf tx = {.buf = &cmd, .len = 1};
    const struct spi_buf_set tx_set = {.buffers = &tx, .count = 1};
    if (!dev || !dev->spi)
    {
        return -EINVAL;
    }
    if (!spi_is_ready_dt(dev->spi))
    {
        return -ENODEV;
    }
    int rc = spi_write_dt(dev->spi, &tx_set);
    k_usleep(150); /* safe reset delay */
    return rc;
}

int ads1220_lib_read_regs(struct ads1220_dev *dev, uint8_t start_reg, uint8_t *buf, size_t len)
{
    if (!dev || !dev->spi || !buf || len == 0)
        return -EINVAL;
    uint8_t cmd = ADS1220_CMD_RREG_BASE | ((start_reg & 0x03) << 2) | (len - 1);
    uint8_t tx[1] = {cmd};
    struct spi_buf tx_buf = {.buf = tx, .len = 1};
    struct spi_buf rx_buf = {.buf = buf, .len = len};
    const struct spi_buf_set tx_set = {.buffers = &tx_buf, .count = 1};
    const struct spi_buf_set rx_set = {.buffers = &rx_buf, .count = 1};
    int rc = spi_transceive_dt(dev->spi, &tx_set, &rx_set);
    return rc;
}

int ads1220_lib_write_regs(struct ads1220_dev *dev, uint8_t start_reg, const uint8_t *buf, size_t len)
{
    if (!dev || !dev->spi || !buf || len == 0)
        return -EINVAL;
    uint8_t cmd = ADS1220_CMD_WREG_BASE | ((start_reg & 0x03) << 2) | (len - 1);
    /* ADS1220 has only a small register set; limit writes to reasonable size
     * and use a stack buffer to avoid heap dependency. */
    if (len > 2)
        return -EINVAL;
    uint8_t tx_local[3];
    tx_local[0] = cmd;
    memcpy(&tx_local[1], buf, len);
    struct spi_buf tx_buf = {.buf = tx_local, .len = len + 1};
    const struct spi_buf_set tx_set = {.buffers = &tx_buf, .count = 1};
    int rc = spi_write_dt(dev->spi, &tx_set);
    return rc;
}

static int ads1220_lib_read_rdata_raw(struct ads1220_dev *dev, int32_t *out_code)
{
    /* Perform a full 4-byte transceive: send RDATA + 3 dummy bytes and read 4
     * bytes back. The useful 24-bit result is in rx[1..3], matching the
     * project's other helper `ads1220_read_data_once`. This avoids issues
     * where sending only a single command byte doesn't clock out the data. */
    uint8_t tx_local[4] = {ADS1220_CMD_RDATA, 0x00, 0x00, 0x00};
    uint8_t rx_local[4] = {0};
    struct spi_buf txb = {.buf = tx_local, .len = sizeof(tx_local)};
    struct spi_buf rxb = {.buf = rx_local, .len = sizeof(rx_local)};
    const struct spi_buf_set tx_set = {.buffers = &txb, .count = 1};
    const struct spi_buf_set rx_set = {.buffers = &rxb, .count = 1};
    int rc = spi_transceive_dt(dev->spi, &tx_set, &rx_set);
    if (rc)
        return rc;
    int32_t code = ((int32_t)rx_local[1] << 16) | ((int32_t)rx_local[2] << 8) | (int32_t)rx_local[3];
    /* sign extend 24-bit */
    if (code & 0x800000)
        code |= 0xFF000000;
    *out_code = code;
    return 0;
}

int ads1220_lib_calibrate(struct ads1220_dev *dev, size_t sample_count)
{
    if (!dev)
        return -EINVAL;
    if (sample_count == 0)
        sample_count = ADS1220_DEFAULT_CAL_SAMPLES;
    const size_t drop = 2;
    int64_t sum = 0;
    size_t collected = 0;
    for (size_t i = 0; i < sample_count + drop; ++i)
    {
        /* trigger a conversion */
        uint8_t start = ADS1220_CMD_START_SYNC;
        struct spi_buf txs = {.buf = &start, .len = 1};
        const struct spi_buf_set tx_set = {.buffers = &txs, .count = 1};
        int rc = spi_write_dt(dev->spi, &tx_set);
        if (rc)
        {
            LOG_WRN("failed to send START: %d", rc);
            return rc;
        }

        /* Small settling delay: some boards need a few tens of microseconds
         * after START before DRDY can change. This increases robustness. */
        k_usleep(50);

        /* wait for DRDY (polling-only) */
        bool drdy_ok = false;
        int attempts = 0;
        const int max_attempts = (500 * 1000) / 50;
        while (attempts++ < max_attempts)
        {
            if (dev->drdy && gpio_is_ready_dt(dev->drdy))
            {
                if (gpio_pin_get_dt(dev->drdy) == 0)
                {
                    drdy_ok = true;
                    break;
                }
            }
            k_usleep(50);
        }
        if (!drdy_ok)
        {
            LOG_WRN("DRDY timeout during calibration");
            return -ETIMEDOUT;
        }

        int32_t code = 0;
        int rc2 = ads1220_lib_read_rdata_raw(dev, &code);
        if (rc2)
            return rc2;
        if (i >= drop)
        {
            sum += code;
            collected++;
        }
        k_msleep(1);
    }
    if (collected == 0)
        return -EIO;
    int32_t avg = (int32_t)(sum / (int64_t)collected);
    dev->offset_code = avg;
    /* compute offset in microvolts */
    int64_t uv = (int64_t)avg * dev->vref_uv / (1 << 23);
    LOG_INF("ADS1220 calibration done: samples=%d avg_code=%d offset_uv=%d", (int)collected, avg, (int)uv);
    return 0;
}

int ads1220_lib_read_sample(struct ads1220_dev *dev, int32_t *raw_code, int32_t *voltage_uv, k_timeout_t timeout)
{
    if (!dev || !raw_code || !voltage_uv)
        return -EINVAL;
    /* Trigger a conversion, wait for DRDY, then read RDATA */
    uint8_t start = ADS1220_CMD_START_SYNC;
    struct spi_buf txs = {.buf = &start, .len = 1};
    const struct spi_buf_set tx_set = {.buffers = &txs, .count = 1};
    int rc = spi_write_dt(dev->spi, &tx_set);
    if (rc) {
        return rc;
    }

    /* small settle */
    k_usleep(50);

    /* derive timeout in ms from k_timeout_t; fall back to 500 ms if zero */
    int64_t timeout_ms = 500;
    if (timeout.ticks == K_TICKS_FOREVER) {
        timeout_ms = 5000;
    } else {
        timeout_ms = (int64_t)k_ticks_to_ms_floor64(timeout.ticks);
        if (timeout_ms <= 0) timeout_ms = 500;
    }

    bool drdy_ok = false;
    /* poll in 50us steps until timeout_ms */
    int attempts = 0;
    const int max_attempts = (int)((timeout_ms * 1000) / 50);
    while (attempts++ < max_attempts) {
        if (dev->drdy && gpio_is_ready_dt(dev->drdy)) {
            if (gpio_pin_get_dt(dev->drdy) == 0) {
                drdy_ok = true;
                break;
            }
        }
        k_usleep(50);
    }

    if (!drdy_ok) {
        return -ETIMEDOUT;
    }

    int32_t code = 0;
    int rc2 = ads1220_lib_read_rdata_raw(dev, &code);
    if (rc2)
        return rc2;
    /* Diagnostic log: show raw ADC code and current offset before correction */
    LOG_DBG("ads1220: raw_code=%d offset_code=%d", code, dev->offset_code);
    int32_t corrected = code - dev->offset_code;
    *raw_code = corrected;
    int64_t uv = (int64_t)corrected * dev->vref_uv / (1 << 23);
    *voltage_uv = (int32_t)uv;
    return 0;
}

int ads1220_set_reg_bits(struct ads1220_dev *dev, uint8_t reg_addr, uint8_t mask, uint8_t value)
{
    if (!dev)
        return -EINVAL;
    uint8_t reg = 0;
    int rc = ads1220_lib_read_regs(dev, reg_addr, &reg, 1);
    if (rc)
        return rc;
    reg &= ~mask;
    reg |= (value & mask);
    rc = ads1220_lib_write_regs(dev, reg_addr, &reg, 1);
    return rc;
}

int ads1220_enable_temperature(struct ads1220_dev *dev, bool enable)
{
    if (!dev)
        return -EINVAL;
    uint8_t mask = ADS1220_REG1_TS;
    uint8_t val = enable ? ADS1220_REG1_TS : 0x00;
    int rc = ads1220_set_reg_bits(dev, ADS1220_REG1_ADDR, mask, val);
    if (rc)
        return rc;
    /* If enabling, give device time to settle and ensure one conversion is produced
     * before user attempts to read. The caller should trigger START and wait for
     * DRDY (or rely on read API that does this). */
    k_usleep(50);
    return 0;
}

int ads1220_read_raw_temp(struct ads1220_dev *dev, int32_t *raw14_signed)
{
    if (!dev || !raw14_signed)
        return -EINVAL;
    int32_t raw24 = 0;
    int rc = ads1220_lib_read_rdata_raw(dev, &raw24);
    if (rc)
        return rc;
    /* raw24 is a sign-extended 24-bit value; temperature is 14-bit left-aligned
     * within the 24-bit field. Right-shift by 10 to obtain 14-bit value. Then
     * interpret as 14-bit two's complement. */
    uint32_t u24 = (uint32_t)raw24 & 0xFFFFFFu;
    uint32_t v14 = (u24 >> 10) & 0x3FFFu;
    int32_t signed14 = 0;
    if (v14 & 0x2000u) {
        /* negative */
        signed14 = (int32_t)(v14) - 0x4000;
    } else {
        signed14 = (int32_t)v14;
    }
    *raw14_signed = signed14;
    return 0;
}

int ads1220_read_temp_c(struct ads1220_dev *dev, float *celsius)
{
    if (!dev || !celsius)
        return -EINVAL;
    int32_t raw14 = 0;
    /* Read-modify-write REG1: enable TS, trigger conversion, wait DRDY, read RDATA, then restore REG1 */
    uint8_t reg1 = 0;
    int rc = ads1220_lib_read_regs(dev, ADS1220_REG1_ADDR, &reg1, 1);
    if (rc)
        return rc;
    uint8_t orig_reg1 = reg1;
    /* set TS bit */
    rc = ads1220_set_reg_bits(dev, ADS1220_REG1_ADDR, ADS1220_REG1_TS, ADS1220_REG1_TS);
    if (rc)
        return rc;

    /* Trigger a conversion */
    uint8_t start = ADS1220_CMD_START_SYNC;
    struct spi_buf txs = {.buf = &start, .len = 1};
    const struct spi_buf_set tx_set = {.buffers = &txs, .count = 1};
    rc = spi_write_dt(dev->spi, &tx_set);
    if (rc) {
        /* attempt to restore reg1 before returning */
        ads1220_lib_write_regs(dev, ADS1220_REG1_ADDR, &orig_reg1, 1);
        return rc;
    }

    /* small settle */
    k_usleep(50);

    /* wait for DRDY similar to ads1220_lib_read_sample */
    bool drdy_ok = false;
    if (dev->drdy && gpio_is_ready_dt(dev->drdy)) {
        if (k_sem_take(&dev->drdy_sem, K_MSEC(200)) == 0) {
            drdy_ok = true;
        }
    }
    if (!drdy_ok) {
        int attempts = 0;
        const int max_attempts = (500 * 1000) / 50;
        while (attempts++ < max_attempts) {
            if (dev->drdy && gpio_is_ready_dt(dev->drdy)) {
                if (gpio_pin_get_dt(dev->drdy) == 0) {
                    drdy_ok = true;
                    break;
                }
            }
            k_usleep(50);
        }
    }
    if (!drdy_ok) {
        /* restore REG1 */
        ads1220_lib_write_regs(dev, ADS1220_REG1_ADDR, &orig_reg1, 1);
        return -ETIMEDOUT;
    }

    rc = ads1220_read_raw_temp(dev, &raw14);
    /* restore REG1 regardless of read result */
    int rc2 = ads1220_lib_write_regs(dev, ADS1220_REG1_ADDR, &orig_reg1, 1);
    if (rc)
        return rc;
    if (rc2)
        return rc2;

    *celsius = (float)raw14 * 0.03125f; /* 1 LSB = 0.03125 °C */
    return 0;
}
