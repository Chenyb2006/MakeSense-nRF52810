/* Sample for ADS1220 lightweight driver */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/spi.h>
#include <ads1220.h>

LOG_MODULE_REGISTER(ads_smoke, LOG_LEVEL_INF);

void main(void)
{
    LOG_INF("ADS1220 smoketest start");

/* Get SPI and DRDY from device tree alias 'ads1220' */
#define ADS1220_NODE DT_ALIAS(ads1220)
    if (!DT_NODE_EXISTS(ADS1220_NODE))
    {
        LOG_ERR("ADS1220 DT alias missing");
        return;
    }

    static const struct spi_dt_spec spi_spec = SPI_DT_SPEC_GET(
        ADS1220_NODE,
        SPI_OP_MODE_MASTER | SPI_WORD_SET(8) | SPI_TRANSFER_MSB | SPI_MODE_CPHA,
        0);

#if DT_NODE_HAS_PROP(DT_PATH(zephyr_user), ads1220_drdy_gpios)
    static const struct gpio_dt_spec drdy = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), ads1220_drdy_gpios);
#else
    static const struct gpio_dt_spec drdy = {0};
#endif

    struct ads1220_config cfg = {.spi = &spi_spec, .drdy = &drdy, .vref_uv = ADS1220_DEFAULT_VREF_UV};
    struct ads1220_dev *dev = NULL;
    int rc = ads1220_lib_init(&dev, &cfg);
    if (rc)
    {
        LOG_ERR("ads1220_init failed: %d", rc);
        return;
    }

    while (1)
    {
        int32_t raw, uv;
        rc = ads1220_lib_read_sample(dev, &raw, &uv, K_MSEC(500));
        if (rc == 0)
        {
            LOG_INF("sample raw=%d uv=%d", raw, uv);
        }
        else
        {
            LOG_WRN("read sample failed: %d", rc);
        }
        k_msleep(1000);
    }
}
