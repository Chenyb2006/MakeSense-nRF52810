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

/* LMP91000 Register Bit Definitions */
/* TIACN (0x10) */
#define LMP91000_TIACN_GAIN_EXT  (0x00 << 2)
#define LMP91000_TIACN_GAIN_2K75 (0x01 << 2)
#define LMP91000_TIACN_GAIN_3K5  (0x02 << 2)
#define LMP91000_TIACN_GAIN_7K   (0x03 << 2)
#define LMP91000_TIACN_GAIN_14K  (0x04 << 2)
#define LMP91000_TIACN_GAIN_35K  (0x05 << 2)
#define LMP91000_TIACN_GAIN_120K (0x06 << 2)
#define LMP91000_TIACN_GAIN_350K (0x07 << 2)

#define LMP91000_TIACN_RLOAD_10  (0x00)
#define LMP91000_TIACN_RLOAD_33  (0x01)
#define LMP91000_TIACN_RLOAD_50  (0x02)
#define LMP91000_TIACN_RLOAD_100 (0x03)

/* REFCN (0x11) */
#define LMP91000_REFCN_SOURCE_EXT (0x01 << 7)
#define LMP91000_REFCN_SOURCE_INT (0x00 << 7)

#define LMP91000_REFCN_INTZ_20    (0x00 << 5)
#define LMP91000_REFCN_INTZ_50    (0x01 << 5)
#define LMP91000_REFCN_INTZ_67    (0x02 << 5)
#define LMP91000_REFCN_INTZ_BYPASS (0x03 << 5)

#define LMP91000_REFCN_SIGN_NEG   (0x00 << 4)
#define LMP91000_REFCN_SIGN_POS   (0x01 << 4)

#define LMP91000_REFCN_BIAS_0PCT  0x00
#define LMP91000_REFCN_BIAS_1PCT  0x01
#define LMP91000_REFCN_BIAS_2PCT  0x02
#define LMP91000_REFCN_BIAS_4PCT  0x03
#define LMP91000_REFCN_BIAS_6PCT  0x04
#define LMP91000_REFCN_BIAS_8PCT  0x05
#define LMP91000_REFCN_BIAS_10PCT 0x06
#define LMP91000_REFCN_BIAS_12PCT 0x07
#define LMP91000_REFCN_BIAS_14PCT 0x08
#define LMP91000_REFCN_BIAS_16PCT 0x09
#define LMP91000_REFCN_BIAS_18PCT 0x0A
#define LMP91000_REFCN_BIAS_20PCT 0x0B
#define LMP91000_REFCN_BIAS_22PCT 0x0C
#define LMP91000_REFCN_BIAS_24PCT 0x0D

/* MODECN (0x12) */
#define LMP91000_MODECN_FET_SHORT_DIS (0x00 << 7)
#define LMP91000_MODECN_FET_SHORT_EN  (0x01 << 7)

#define LMP91000_MODECN_OP_MODE_DEEP_SLEEP (0x00)
#define LMP91000_MODECN_OP_MODE_2_LEAD     (0x01)
#define LMP91000_MODECN_OP_MODE_STANDBY    (0x02)
#define LMP91000_MODECN_OP_MODE_AMPEROMETRIC (0x03)
#define LMP91000_MODECN_OP_MODE_TIA_OFF    (0x06)
#define LMP91000_MODECN_OP_MODE_TIA_ON     (0x07)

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
