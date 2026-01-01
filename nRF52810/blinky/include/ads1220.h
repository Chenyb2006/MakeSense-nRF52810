/* Lightweight ADS1220 driver header */
#ifndef ADS1220_H_
#define ADS1220_H_

#include <zephyr/types.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/kernel.h>

/* Commands */
#define ADS1220_CMD_RESET 0x06
#define ADS1220_CMD_START_SYNC 0x08
#define ADS1220_CMD_POWERDOWN 0x02
#define ADS1220_CMD_RDATA 0x10
#define ADS1220_CMD_RREG_BASE 0x20
#define ADS1220_CMD_WREG_BASE 0x40

/* Registers */
#define ADS1220_REG0_ADDR 0x00
#define ADS1220_REG1_ADDR 0x01
#define ADS1220_REG2_ADDR 0x02
#define ADS1220_REG3_ADDR 0x03

/* REG0 masks */
#define ADS1220_REG0_MUX_MASK 0xF0
#define ADS1220_REG0_MUX_SHIFT 4
#define ADS1220_REG0_GAIN_MASK 0x0E
#define ADS1220_REG0_GAIN_SHIFT 1
#define ADS1220_REG0_PGA_BYPASS 0x01

/* REG1 masks */
#define ADS1220_REG1_DR_MASK 0xE0
#define ADS1220_REG1_DR_SHIFT 5
#define ADS1220_REG1_MODE_MASK 0x18
#define ADS1220_REG1_MODE_SHIFT 3
#define ADS1220_REG1_CM 0x04
#define ADS1220_REG1_TS 0x02
#define ADS1220_REG1_BCS 0x01

/* Defaults */
#define ADS1220_DEFAULT_DR_INDEX 0x03 /* 175 SPS */
#define ADS1220_DEFAULT_GAIN 0x00     /* gain = 1 */
/* 00：正常模式，20SPS 至 1kSPS；01：占空比模式，低功耗，5SPS 至 250SPS；10：Turbo模式，高精度高速率高功耗，40SPS 至 2kSPS*/
#define ADS1220_DEFAULT_MODE 0x02     
/* Default conversion mode: 0 = single-shot, 1 = continuous */
#define ADS1220_DEFAULT_CM 1

/* Calibration samples default */
#define ADS1220_DEFAULT_CAL_SAMPLES 32

/* VREF default: internal 2.048V in microvolts */
#define ADS1220_DEFAULT_VREF_UV 2048000

struct ads1220_config
{
    const struct spi_dt_spec *spi;
    const struct gpio_dt_spec *drdy;
    const struct gpio_dt_spec *cs;    /* optional */
    const struct gpio_dt_spec *reset; /* optional */
    uint32_t vref_uv;
};

/* Opaque device context */
struct ads1220_dev;

/* Library-prefixed API to avoid name collisions with existing project helpers */
int ads1220_lib_init(struct ads1220_dev **out_dev, const struct ads1220_config *cfg);
int ads1220_lib_reset(struct ads1220_dev *dev);
int ads1220_lib_read_regs(struct ads1220_dev *dev, uint8_t start_reg, uint8_t *buf, size_t len);
int ads1220_lib_write_regs(struct ads1220_dev *dev, uint8_t start_reg, const uint8_t *buf, size_t len);
int ads1220_lib_calibrate(struct ads1220_dev *dev, size_t sample_count);
int ads1220_lib_read_sample(struct ads1220_dev *dev, int32_t *raw_code, int32_t *voltage_uv, k_timeout_t timeout);

/* Temperature sensor helpers */
int ads1220_set_reg_bits(struct ads1220_dev *dev, uint8_t reg_addr, uint8_t mask, uint8_t value);
int ads1220_enable_temperature(struct ads1220_dev *dev, bool enable);
int ads1220_read_raw_temp(struct ads1220_dev *dev, int32_t *raw14_signed);
int ads1220_read_temp_c(struct ads1220_dev *dev, float *celsius);

#endif /* ADS1220_H_ */
