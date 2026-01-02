/* Lightweight LMP91000 helper library header */
#ifndef LMP91000_H_
#define LMP91000_H_

#include <zephyr/types.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <stdbool.h>

/* Registers */
#define LMP91000_REG_STATUS 0x00
#define LMP91000_REG_LOCK   0x01
#define LMP91000_REG_TIACN  0x10
#define LMP91000_REG_REFCN  0x11
#define LMP91000_REG_MODECN 0x12

struct lmp91000_config
{
    const struct i2c_dt_spec *i2c;
    const struct gpio_dt_spec *enable;   /* optional (MENB/EN), active per DT flags */
    const struct gpio_dt_spec *int_gpio; /* optional */
};

struct lmp91000_regs_config
{
    uint8_t tiacn;
    uint8_t refcn;
    uint8_t modecn;
};

/* Opaque device context */
struct lmp91000_dev;

int lmp91000_lib_init(struct lmp91000_dev **out_dev, const struct lmp91000_config *cfg);

int lmp91000_lib_reg_read(struct lmp91000_dev *dev, uint8_t reg, uint8_t *val);
int lmp91000_lib_reg_write(struct lmp91000_dev *dev, uint8_t reg, uint8_t val);

int lmp91000_lib_read_status(struct lmp91000_dev *dev, uint8_t *status);
int lmp91000_lib_unlock(struct lmp91000_dev *dev);

int lmp91000_lib_apply_config(struct lmp91000_dev *dev,
                              const struct lmp91000_regs_config *cfg,
                              bool verify_readback);

void lmp91000_lib_dump_regs(struct lmp91000_dev *dev, const char *tag);

/* Convenience macro: build a register config struct from DT properties. */
#define LMP91000_REGS_CONFIG_FROM_DT(node_id) \
    ((struct lmp91000_regs_config){           \
        .tiacn = (uint8_t)DT_PROP(node_id, tiacn), \
        .refcn = (uint8_t)DT_PROP(node_id, refcn), \
        .modecn = (uint8_t)DT_PROP(node_id, modecn), \
    })

#endif /* LMP91000_H_ */
