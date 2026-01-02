/* Lightweight LMP91000 helper library implementation */
#include <lmp91000.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <string.h>

LOG_MODULE_REGISTER(lmp91000, LOG_LEVEL_INF);

struct lmp91000_dev
{
    struct i2c_dt_spec i2c;
    struct gpio_dt_spec enable;
    struct gpio_dt_spec int_gpio;
    bool has_enable;
    bool has_int;
};

/* Single static instance to avoid dependency on kernel heap (k_malloc). */
static struct lmp91000_dev lmp91000_static_dev;
static bool lmp91000_static_in_use = false;

static bool gpio_spec_ready(const struct gpio_dt_spec *spec)
{
    return spec != NULL && spec->port != NULL && gpio_is_ready_dt(spec);
}

static int lmp91000_assert_enable(struct lmp91000_dev *dev)
{
    if (dev == NULL || !dev->has_enable)
    {
        return 0;
    }

    if (!gpio_is_ready_dt(&dev->enable))
    {
        return -ENODEV;
    }

    int ret = gpio_pin_configure_dt(&dev->enable, GPIO_OUTPUT_INACTIVE);
    if (ret != 0)
    {
        return ret;
    }

    k_msleep(2);

    /* Logical '1' means active even if GPIO_ACTIVE_LOW. */
    ret = gpio_pin_set_dt(&dev->enable, 1);
    if (ret != 0)
    {
        return ret;
    }

    k_msleep(10);
    return 0;
}

int lmp91000_lib_init(struct lmp91000_dev **out_dev, const struct lmp91000_config *cfg)
{
    if (out_dev == NULL || cfg == NULL || cfg->i2c == NULL)
    {
        return -EINVAL;
    }

    if (lmp91000_static_in_use)
    {
        return -EBUSY;
    }

    struct lmp91000_dev *dev = &lmp91000_static_dev;
    memset(dev, 0, sizeof(*dev));
    lmp91000_static_in_use = true;

    dev->i2c = *cfg->i2c;

    dev->has_enable = false;
    if (gpio_spec_ready(cfg->enable))
    {
        dev->enable = *cfg->enable;
        dev->has_enable = true;
    }

    dev->has_int = false;
    if (gpio_spec_ready(cfg->int_gpio))
    {
        dev->int_gpio = *cfg->int_gpio;
        dev->has_int = true;
    }

    if (!device_is_ready(dev->i2c.bus))
    {
        return -ENODEV;
    }

    int ret = lmp91000_assert_enable(dev);
    if (ret != 0)
    {
        LOG_WRN("LMP91000 enable assert failed: %d", ret);
        /* Keep going; some boards may hard-wire MENB. */
    }

    /* Probe by reading STATUS (more meaningful than a zero-length write). */
    uint8_t status = 0;
    ret = i2c_reg_read_byte_dt(&dev->i2c, LMP91000_REG_STATUS, &status);
    if (ret != 0)
    {
        LOG_ERR("LMP91000 STATUS read failed: %d", ret);
        return ret;
    }

    *out_dev = dev;
    return 0;
}

int lmp91000_lib_reg_read(struct lmp91000_dev *dev, uint8_t reg, uint8_t *val)
{
    if (dev == NULL || val == NULL)
    {
        return -EINVAL;
    }
    return i2c_reg_read_byte_dt(&dev->i2c, reg, val);
}

int lmp91000_lib_reg_write(struct lmp91000_dev *dev, uint8_t reg, uint8_t val)
{
    if (dev == NULL)
    {
        return -EINVAL;
    }
    return i2c_reg_write_byte_dt(&dev->i2c, reg, val);
}

int lmp91000_lib_read_status(struct lmp91000_dev *dev, uint8_t *status)
{
    return lmp91000_lib_reg_read(dev, LMP91000_REG_STATUS, status);
}

int lmp91000_lib_unlock(struct lmp91000_dev *dev)
{
    return lmp91000_lib_reg_write(dev, LMP91000_REG_LOCK, 0x00);
}

int lmp91000_lib_apply_config(struct lmp91000_dev *dev,
                              const struct lmp91000_regs_config *cfg,
                              bool verify_readback)
{
    if (dev == NULL || cfg == NULL)
    {
        return -EINVAL;
    }

    int ret = lmp91000_lib_unlock(dev);
    if (ret != 0)
    {
        LOG_ERR("LMP91000 unlock failed: %d", ret);
        return ret;
    }

    (void)lmp91000_lib_reg_write(dev, LMP91000_REG_TIACN, cfg->tiacn);
    (void)lmp91000_lib_reg_write(dev, LMP91000_REG_REFCN, cfg->refcn);
    (void)lmp91000_lib_reg_write(dev, LMP91000_REG_MODECN, cfg->modecn);

    if (!verify_readback)
    {
        return 0;
    }

    uint8_t r_tiacn = 0, r_refcn = 0, r_modecn = 0;
    int r1 = lmp91000_lib_reg_read(dev, LMP91000_REG_TIACN, &r_tiacn);
    int r2 = lmp91000_lib_reg_read(dev, LMP91000_REG_REFCN, &r_refcn);
    int r3 = lmp91000_lib_reg_read(dev, LMP91000_REG_MODECN, &r_modecn);
    if (r1 != 0 || r2 != 0 || r3 != 0)
    {
        return (r1 != 0) ? r1 : (r2 != 0) ? r2 : r3;
    }

    if (r_tiacn != cfg->tiacn || r_refcn != cfg->refcn || r_modecn != cfg->modecn)
    {
        LOG_WRN("LMP91000 cfg mismatch: wrote %02x/%02x/%02x read %02x/%02x/%02x",
                cfg->tiacn,
                cfg->refcn,
                cfg->modecn,
                r_tiacn,
                r_refcn,
                r_modecn);
        return -EIO;
    }

    return 0;
}

void lmp91000_lib_dump_regs(struct lmp91000_dev *dev, const char *tag)
{
    if (dev == NULL)
    {
        return;
    }

    uint8_t v = 0;
    if (tag != NULL)
    {
        LOG_INF("%s", tag);
    }

    if (lmp91000_lib_reg_read(dev, LMP91000_REG_STATUS, &v) == 0)
    {
        LOG_INF("  STATUS 0x%02x", v);
    }
    if (lmp91000_lib_reg_read(dev, LMP91000_REG_LOCK, &v) == 0)
    {
        LOG_INF("  LOCK   0x%02x", v);
    }
    if (lmp91000_lib_reg_read(dev, LMP91000_REG_TIACN, &v) == 0)
    {
        LOG_INF("  TIACN  0x%02x", v);
    }
    if (lmp91000_lib_reg_read(dev, LMP91000_REG_REFCN, &v) == 0)
    {
        LOG_INF("  REFCN  0x%02x", v);
    }
    if (lmp91000_lib_reg_read(dev, LMP91000_REG_MODECN, &v) == 0)
    {
        LOG_INF("  MODECN 0x%02x", v);
    }
}
