/*
 * Sense Task implementation
 * Adapted from reference SenseTask.c
 */

#include "sense_task.h"
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>
#include <stdio.h>
#include <math.h>
#include <SEGGER_RTT.h>
#include "ble_sample_service.h" /* For notifying BLE if needed, or we just RTT */

LOG_MODULE_REGISTER(sense_task, LOG_LEVEL_INF);

/* LED for visual feedback */
#define LED0_NODE DT_ALIAS(led0)
#if DT_NODE_EXISTS(LED0_NODE)
static const struct gpio_dt_spec s_led = GPIO_DT_SPEC_GET(LED0_NODE, gpios);
#else
static const struct gpio_dt_spec s_led = {0};
#endif
static bool s_led_ready = false;

/* Blink LED twice for visual feedback */
static void blink_led_twice(void)
{
    if (!s_led_ready || s_led.port == NULL) return;
    for (int i = 0; i < 2; i++) {
        gpio_pin_set_dt(&s_led, 1);
        k_msleep(100);
        gpio_pin_set_dt(&s_led, 0);
        k_msleep(100);
    }
}

void sense_task_init_led(void)
{
    if (s_led.port != NULL && gpio_is_ready_dt(&s_led)) {
        gpio_pin_configure_dt(&s_led, GPIO_OUTPUT_INACTIVE);
        s_led_ready = true;
        LOG_INF("Sense task LED initialized");
    }
}

/* Global variable for J-Scope monitoring (1-second average) */
volatile float g_sense_current_avg_ua = 0.0f;
/* Global variable for J-Scope monitoring (Instantaneous) */
volatile float g_sense_current_ua = 0.0f;

/* Auto-Zero state variables */
static float s_zero_offset_ua = 0.0f;
static bool s_zero_done = false;

/* Sliding window buffer for auto-zero (declared here for reset access) */
static float s_win_buf[APP_AUTO_ZERO_SAMPLES];
static int s_win_idx = 0;
static int s_win_count = 0;
static uint32_t s_zero_start_ms = 0;

void sense_task_request_zero(void)
{
    LOG_INF("Zero requested via BLE");
    SEGGER_RTT_WriteString(0, "Zero requested via BLE\n");
    
    /* Reset auto-zero state */
    s_zero_done = false;
    s_zero_offset_ua = 0.0f;
    s_win_idx = 0;
    s_win_count = 0;
    s_zero_start_ms = 0;
}

/* Helper to get R_TIA from gain bits */
static uint32_t get_tia_ohm(uint8_t gain_bits)
{
    switch (gain_bits & 0x1C) { /* Mask for bits [4:2] though macros already shifted */
        case LMP91000_TIACN_GAIN_EXT:  return TIA_GAIN_EXT_OHM;
        case LMP91000_TIACN_GAIN_2K75: return TIA_GAIN_2K75_OHM;
        case LMP91000_TIACN_GAIN_3K5:  return TIA_GAIN_3K5_OHM;
        case LMP91000_TIACN_GAIN_7K:   return TIA_GAIN_7K_OHM;
        case LMP91000_TIACN_GAIN_14K:  return TIA_GAIN_14K_OHM;
        case LMP91000_TIACN_GAIN_35K:  return TIA_GAIN_35K_OHM;
        case LMP91000_TIACN_GAIN_120K: return TIA_GAIN_120K_OHM;
        case LMP91000_TIACN_GAIN_350K: return TIA_GAIN_350K_OHM;
        default: return 0;
    }
}

/* 
 * Calculate Bias register value from voltage (mV) 
 * The LMP91000 bias is a percentage of VREF.
 * VREF is internal (2.5V or set by REFCN). 
 * Assuming VREF = 2500mV.
 * Bias code mapping:
 * 0%: 0, 1%: 1 ... 24%: 13 (0xD)
 * 
 * Wait, existing macros are:
 * LMP91000_REFCN_BIAS_0PCT ... 24PCT.
 * 
 * Reference check: 
 * "desired_dac_out[i] = bias / TIA_BIAS[i + 1]" in reference is confusing.
 * Reference line 28: lmp91000.vref = 2500;
 * Reference line 29: LMP91000_SetBias(BIAS_04PCT);
 * 
 * It seems the reference calculates which bias % to pick to match the 'bias' mV requested.
 * Bias_V = Vref * (Bias_Reg_Percent)
 * We need to find closest match.
 * 
 * Available percentages: 0, 1, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24.
 */

static const float BIAS_PCT[] = {
    0.00f, 0.01f, 0.02f, 0.04f, 0.06f, 0.08f, 0.10f, 
    0.12f, 0.14f, 0.16f, 0.18f, 0.20f, 0.22f, 0.24f
};

static const uint8_t BIAS_CODES[] = {
    LMP91000_REFCN_BIAS_0PCT, LMP91000_REFCN_BIAS_1PCT, LMP91000_REFCN_BIAS_2PCT,
    LMP91000_REFCN_BIAS_4PCT, LMP91000_REFCN_BIAS_6PCT, LMP91000_REFCN_BIAS_8PCT,
    LMP91000_REFCN_BIAS_10PCT, LMP91000_REFCN_BIAS_12PCT, LMP91000_REFCN_BIAS_14PCT,
    LMP91000_REFCN_BIAS_16PCT, LMP91000_REFCN_BIAS_18PCT, LMP91000_REFCN_BIAS_20PCT,
    LMP91000_REFCN_BIAS_22PCT, LMP91000_REFCN_BIAS_24PCT
};

/* Start VREF_MV should be configurable or define. Assuming 2500 for now based on main.c */
#define SYSTEM_VREF_MV 2500

static uint8_t calc_bias_register(int16_t bias_mv, uint8_t *sign_out)
{
    /* Bias is signed. */
    if (bias_mv < 0) {
        *sign_out = LMP91000_REFCN_SIGN_NEG;
        bias_mv = -bias_mv;
    } else {
        *sign_out = LMP91000_REFCN_SIGN_POS;
    }

    /* Find closest percentage */
    int best_idx = 0;
    int32_t min_diff = 100000;

    for (int i = 0; i < 14; i++) {
        int32_t val = (int32_t)(SYSTEM_VREF_MV * BIAS_PCT[i]);
        int32_t diff = bias_mv - val;
        if (diff < 0) diff = -diff;
        
        if (diff < min_diff) {
            min_diff = diff;
            best_idx = i;
        }
    }
    return BIAS_CODES[best_idx];
}

static void set_bias_helper(struct lmp91000_dev *lmp, int16_t bias_mv)
{
    uint8_t sign = 0;
    uint8_t bias_code = calc_bias_register(bias_mv, &sign);
    
    /* We need to Read-Isolate-Modify-Write REFCN */
    uint8_t refcn = 0;
    lmp91000_lib_reg_read(lmp, LMP91000_REG_REFCN, &refcn);
    
    /* Clear BIAS and SIGN bits */
    refcn &= ~(0x0F | (1 << 4)); 
    
    /* Set new values */
    refcn |= (bias_code & 0x0F);
    refcn |= (sign & 0x10); // Check bit pos. Macro: LMP91000_REFCN_SIGN_POS is (0x01 << 4) = 0x10.
    
    lmp91000_lib_reg_write(lmp, LMP91000_REG_REFCN, refcn);
}

void sense_task_run_multivolts(struct lmp91000_dev *lmp, struct ads1220_dev *ads,
                               uint8_t gain,
                               int16_t preV, uint32_t t0,
                               int16_t v1, uint32_t t1,
                               int16_t v2, uint32_t t2,
                               uint16_t samples, uint8_t range)
{
    LOG_INF("Starting MultiVolts Task");
    
    /* Configure LMP91000 basic settings */
    /* 3-lead, Internal Zero 50%, Ref Source Internal (assuming), FET Short Disable */
    struct lmp91000_regs_config cfg;
    cfg.tiacn = gain | LMP91000_TIACN_RLOAD_10; /* default Rload 10 ohm */
    cfg.refcn = LMP91000_REFCN_SOURCE_EXT | LMP91000_REFCN_INTZ_50; /* Base refcn */
    cfg.modecn = LMP91000_MODECN_FET_SHORT_DIS | LMP91000_MODECN_OP_MODE_AMPEROMETRIC;
    
    lmp91000_lib_apply_config(lmp, &cfg, true);
    
    int16_t voltages[3] = {preV, v1, v2};
    uint32_t times[3] = {t0, t1, t2};
    
    // Print header
    char header[64];
    /* Unit from range? Reference logic: (range == 12) ? "pA" ... */
    /* Assuming range is exponent? 10^-range? */
    /* Actually reference: const char *unit = (range == 12) ? "pA" ... */
    /* In ref: current = pow(10, range) * measured. */
    const char *unit = (range == 12) ? "pA" : (range == 9) ? "nA" : (range == 6) ? "uA" : (range == 3) ? "mA" : "?";
    snprintf(header, sizeof(header), "Voltage(mV),Time(ms),Current(%s)\n", unit);
    SEGGER_RTT_WriteString(0, header);

    uint32_t r_tia = get_tia_ohm(gain);
    if (r_tia == 0) r_tia = 2750; /* avoid div by 0, default */

    for (int i = 0; i < 3; i++) {
        if (times[i] == 0) continue;
        
        set_bias_helper(lmp, voltages[i]);
        
        uint32_t interval = 100; // Default
        if (samples > 0) interval = times[i] / samples;
        if (interval < 10) interval = 10; // limitation
        
        uint32_t start = k_uptime_get_32();
        while (k_uptime_get_32() - start < times[i]) {
            int32_t raw=0, uv=0;
            ads1220_lib_read_sample(ads, &raw, &uv, K_MSEC(100));
            
            float current_uA = (float)uv / (float)r_tia;
            float val_to_print = current_uA; 
            if (range == 9) val_to_print *= 1000.0f; // nA
            if (range == 12) val_to_print *= 1000000.0f; // pA
            if (range == 3) val_to_print /= 1000.0f; // mA

            char buf[64];
            snprintf(buf, sizeof(buf), "%d,%u,%.3f\n", voltages[i], k_uptime_get_32(), (double)val_to_print);
            SEGGER_RTT_WriteString(0, buf);
            
            k_msleep(interval);
        }
    }
    
    /* Restore/Standby */
     set_bias_helper(lmp, 0);
}

void sense_task_run_common(struct lmp91000_dev *lmp, struct ads1220_dev *ads,
                           uint8_t gain, int16_t bias, uint32_t time, 
                           uint16_t samples, uint8_t range)
{
    LOG_INF("Starting Common Sense Task");

    struct lmp91000_regs_config cfg;
    cfg.tiacn = gain | LMP91000_TIACN_RLOAD_10;
    cfg.refcn = LMP91000_REFCN_SOURCE_EXT | LMP91000_REFCN_INTZ_50;
    cfg.modecn = LMP91000_MODECN_FET_SHORT_DIS | LMP91000_MODECN_OP_MODE_AMPEROMETRIC;

    lmp91000_lib_apply_config(lmp, &cfg, true);

    char header[128];
    const char *unit = (range == 12) ? "pA" : (range == 9) ? "nA" : (range == 6) ? "uA" : (range == 3) ? "mA" : "?";
    snprintf(header, sizeof(header), "Bias(mV),Time(ms),AvgCur(uA),AvgVolts(mV),AdjCur(uA),AdjVolts(mV)\n");
    SEGGER_RTT_WriteString(0, header);
    
    /* Internal Zero voltage in mV (VREF_EXT=2.5V, INTZ=50%) */
    const float internal_zero_mv = 2500.0f * 0.50f;  /* 1250 mV */
    
    set_bias_helper(lmp, bias);
    
    /* Debug: Dump registers to confirm configuration */
    lmp91000_lib_dump_regs(lmp, "LMP Regs Check");
    
    uint32_t interval = 100;
    if (samples > 0) interval = time / samples;
    if (interval < 10) interval = 10;
    
    uint32_t start = k_uptime_get_32();
    uint32_t r_tia = get_tia_ohm(gain);
    if (r_tia == 0) r_tia = 2750;

    /* To support averaging */
    float sum_val_print = 0.0f;
    int acc_count = 0;
    
    while (k_uptime_get_32() - start < time) {
        int32_t raw=0, uv=0;
        ads1220_lib_read_sample(ads, &raw, &uv, K_MSEC(100));
        
        float current_uA = (float)uv / (float)r_tia;

#if APP_ENABLE_AUTO_ZERO
        /* Calibration Logic */
        if (!s_zero_done) {
            /* Use global variables (s_win_buf, s_win_idx, s_win_count, s_zero_start_ms)
             * to allow BLE command to reset the auto-zero process */

            if (s_zero_start_ms == 0) {
                s_zero_start_ms = k_uptime_get_32();
                ble_string_notify("调零中...");  /* Notify BLE: zeroing in progress */
            }

            /* Add sample to sliding window */
            s_win_buf[s_win_idx] = current_uA;
            s_win_idx = (s_win_idx + 1) % APP_AUTO_ZERO_SAMPLES;
            if (s_win_count < APP_AUTO_ZERO_SAMPLES) s_win_count++;

            /* Only check stability if window is full */
            if (s_win_count >= APP_AUTO_ZERO_SAMPLES) {
                 float w_min = 100000.0f;
                 float w_max = -100000.0f;
                 float w_sum = 0.0f;
                 
                 for(int i=0; i<APP_AUTO_ZERO_SAMPLES; i++) {
                     float v = s_win_buf[i];
                     if(v < w_min) w_min = v;
                     if(v > w_max) w_max = v;
                     w_sum += v;
                 }
                 
                 float peak_to_peak = w_max - w_min;
                 
                 /* Check 1: Is it stable? */
                 if (peak_to_peak <= APP_AUTO_ZERO_STABLE_THRESHOLD_UA) {
                     s_zero_offset_ua = w_sum / (float)APP_AUTO_ZERO_SAMPLES;
                     s_zero_done = true;
                     
                     char msg[96];
                     snprintf(msg, sizeof(msg), "Stable! P-P=%.3f, Offset=%.3f uA\n", (double)peak_to_peak, (double)s_zero_offset_ua);
                     SEGGER_RTT_WriteString(0, msg);
                     ble_string_notify("调零完成");  /* Notify BLE: zeroing complete */
                     blink_led_twice();  /* Visual feedback */
                 }
                 /* Check 2: Timeout? Force use average if verified */
                 else {
                     uint32_t elapsed = k_uptime_get_32() - s_zero_start_ms;
                     if (elapsed > APP_AUTO_ZERO_TIMEOUT_MS) {
                         s_zero_offset_ua = w_sum / (float)APP_AUTO_ZERO_SAMPLES;
                         s_zero_done = true;
                         
                         char msg[96];
                         snprintf(msg, sizeof(msg), "Timeout (%dms)! Forced Offset=%.3f uA\n", elapsed, (double)s_zero_offset_ua);
                         SEGGER_RTT_WriteString(0, msg);
                         ble_string_notify("调零超时");  /* Notify BLE: zeroing timeout */
                         blink_led_twice();  /* Visual feedback */
                     }
                 }
            }

            /* Only continue (skip normal processing) if still zeroing */
            if (!s_zero_done) {
                k_msleep(interval);
                continue;
            }
        }

        /* Apply Offset */
        current_uA -= s_zero_offset_ua;
#endif

        float val_to_print = current_uA; 
        if (range == 9) val_to_print *= 1000.0f; // nA
        if (range == 12) val_to_print *= 1000000.0f; // pA
        if (range == 3) val_to_print /= 1000.0f; // mA

        /* Update global variable for J-Scope (Instantaneous) */
        g_sense_current_ua = val_to_print;

        /* Accumulate for averaging */
        sum_val_print += val_to_print;
        acc_count++;

        /* 1s average */
        /* If interval is APP_SAMPLE_INTERVAL_MS, then 1000ms needs (1000 / APP_SAMPLE_INTERVAL_MS) samples */
        if (acc_count >= (1000 / APP_SAMPLE_INTERVAL_MS)) {
            float avg = sum_val_print / (float)acc_count;
            
            /* Update global variable for J-Scope */
            g_sense_current_avg_ua = avg; 
            
            float avg_mv = (avg * (float)r_tia) / 1000.0f;

#if APP_ENABLE_AUTO_ZERO
            /* Auto-zero already subtracted the Internal Zero + sensor baseline
             * from current_uA, so avg/avg_mv are pure signal values. */
            float adj_ua = avg;
            float adj_mv = avg_mv;
#else
            float adj_mv = avg_mv - internal_zero_mv;
            float adj_ua = (adj_mv * 1000.0f) / (float)r_tia;
#endif

            char buf[128];
            snprintf(buf, sizeof(buf), "%d,%u,%.3f,%.3f,%.3f,%.3f\n", bias, k_uptime_get_32(), (double)avg, (double)avg_mv, (double)adj_ua, (double)adj_mv);
            SEGGER_RTT_WriteString(0, buf);

            /* Reset accumulator */
            sum_val_print = 0.0f;
            acc_count = 0;

             /* Notify BLE at 1Hz (Average data) */
             /* 1. Binary Packet - send adjusted values */
             struct makesense_sample_packet pkt = {
                 .uptime_ms = k_uptime_get_32(),
                 .adj_raw = raw,
                 .adj_uv = (int32_t)(adj_mv * 1000.0f),  /* Adjusted voltage in uV */
                 .temp_centi_c = 0, 
                 .flags = 0x0001
              };
              int err = ble_sample_notify(&pkt);
              if (err == -EACCES) {
                  LOG_DBG("Binary notify skipped: not subscribed");
              } else if (err < 0) {
                  LOG_WRN("Binary notify failed: %d", err);
              }
 
              /* 2. String Packet - send adjusted current for Plotter compatibility */
              char str_buf[32];
              snprintf(str_buf, sizeof(str_buf), "%.3f", (double)adj_ua);
              err = ble_string_notify(str_buf);
              if (err == -EACCES) {
                  LOG_DBG("String notify skipped: not subscribed");
              } else if (err < 0) {
                  LOG_WRN("String notify failed: %d", err);
              }
        }

        /* 
         * REMOVED per-sample notification to satisfy "1Hz update" requirement.
         * The BLE update is now handled inside the 1-second average block above.
         */

        k_msleep(interval);
    }
    
    /* Finish */
    set_bias_helper(lmp, 0);
}
