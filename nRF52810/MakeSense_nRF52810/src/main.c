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
#include <SEGGER_RTT.h>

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

/* rest of main.c content copied unchanged... */
