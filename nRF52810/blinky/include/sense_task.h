/*
 * Sense Task header
 * Adapted from reference SenseTask.h for Zephyr/nRF52810
 */

#ifndef SENSE_TASK_H_
#define SENSE_TASK_H_

#include <zephyr/types.h>
#include <stdint.h>
#include "lmp91000.h"
#include "ads1220.h"

#include "ads1220.h"
#include "app_config.h"

/* Auto-Zero is now controlled by APP_ENABLE_AUTO_ZERO in app_config.h */

/* TIA Gain Resistance values in Ohms */
#define TIA_GAIN_EXT_OHM   0 // External
#define TIA_GAIN_2K75_OHM  2750
#define TIA_GAIN_3K5_OHM   3500
#define TIA_GAIN_7K_OHM    7000
#define TIA_GAIN_14K_OHM   14000
#define TIA_GAIN_35K_OHM   35000
#define TIA_GAIN_120K_OHM  120000
#define TIA_GAIN_350K_OHM  350000

/* Map register gain bits to Ohms - helper function needed or array */

/*
 * Run a multi-step potential sensing task (Amperometry with steps)
 * 
 * gain: TIA gain setting (LMP91000_TIACN_GAIN_*)
 * preV: Pre-conditioning voltage (bias) in mV (or code? ref uses int16_t)
 * t0: Duration of pre-conditioning in ms
 * v1: Voltage 1 in mV
 * t1: Duration of step 1 in ms
 * v2: Voltage 2 in mV
 * t2: Duration of step 2 in ms
 * samples: Number of samples?? Reference uses it to calculate interval = time / samples. 
 *          Ideally we just specify sampling rate or interval.
 * range: Not sure what 'range' is in reference, maybe current range exponent?
 *        Ref: pow(10, range) * current. 
 *        If ADS gives uV, current = uV / R.
 */
void sense_task_run_multivolts(struct lmp91000_dev *lmp, struct ads1220_dev *ads,
                               uint8_t gain,
                               int16_t preV, uint32_t t0,
                               int16_t v1, uint32_t t1,
                               int16_t v2, uint32_t t2,
                               uint16_t samples, uint8_t range);

/*
 * Run a constant potential sensing task (Amperometry)
 */
void sense_task_run_common(struct lmp91000_dev *lmp, struct ads1220_dev *ads,
                           uint8_t gain, int16_t bias, uint32_t time, 
                           uint16_t samples, uint8_t range);

/**
 * @brief 初始化 Sense Task 使用的 LED（用于调零成功反馈）
 */
void sense_task_init_led(void);

/**
 * @brief 请求重新执行调零（可由 BLE 命令触发）
 * 
 * 调用此函数会重置调零状态，下一个采样周期会重新执行自动调零逻辑
 */
void sense_task_request_zero(void);

#endif /* SENSE_TASK_H_ */
