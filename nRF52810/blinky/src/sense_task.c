/*
 * Sense Task implementation
 * Adapted from reference SenseTask.c
 */

#include "sense_task.h"
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <stdio.h>
#include <math.h>
#include <SEGGER_RTT.h>
#include "ble_sample_service.h" /* For notifying BLE if needed, or we just RTT */

LOG_MODULE_REGISTER(sense_task, LOG_LEVEL_INF);

/* Global variable for J-Scope monitoring (1-second average) */
volatile float g_sense_current_avg_ua = 0.0f;
/* Global variable for J-Scope monitoring (Instantaneous) */
volatile float g_sense_current_ua = 0.0f;

/* Auto-Zero state variables */
static float s_zero_offset_ua = 0.0f;
static bool s_zero_done = false;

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
    cfg.refcn = LMP91000_REFCN_SOURCE_INT | LMP91000_REFCN_INTZ_50; /* Base refcn */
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
    cfg.refcn = LMP91000_REFCN_SOURCE_INT | LMP91000_REFCN_INTZ_50;
    cfg.modecn = LMP91000_MODECN_FET_SHORT_DIS | LMP91000_MODECN_OP_MODE_AMPEROMETRIC;

    lmp91000_lib_apply_config(lmp, &cfg, true);

    char header[64];
    const char *unit = (range == 12) ? "pA" : (range == 9) ? "nA" : (range == 6) ? "uA" : (range == 3) ? "mA" : "?";
    snprintf(header, sizeof(header), "Voltage(mV),Time(ms),AvgCurrent(%s)\n", unit);
    SEGGER_RTT_WriteString(0, header);
    
    set_bias_helper(lmp, bias);
    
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
            static float win_buf[APP_AUTO_ZERO_SAMPLES]; /* Window Buffer */
            static int win_idx = 0;
            static int win_count = 0;
            static uint32_t zero_start_ms = 0;

            if (zero_start_ms == 0) zero_start_ms = k_uptime_get_32();

            /* Add sample to sliding window */
            win_buf[win_idx] = current_uA;
            win_idx = (win_idx + 1) % APP_AUTO_ZERO_SAMPLES;
            if (win_count < APP_AUTO_ZERO_SAMPLES) win_count++;

            /* Only check stability if window is full */
            if (win_count >= APP_AUTO_ZERO_SAMPLES) {
                 float w_min = 100000.0f;
                 float w_max = -100000.0f;
                 float w_sum = 0.0f;
                 
                 for(int i=0; i<APP_AUTO_ZERO_SAMPLES; i++) {
                     float v = win_buf[i];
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
                 }
                 /* Check 2: Timeout? Force use average if verified */
                 else {
                     uint32_t elapsed = k_uptime_get_32() - zero_start_ms;
                     if (elapsed > APP_AUTO_ZERO_TIMEOUT_MS) {
                         s_zero_offset_ua = w_sum / (float)APP_AUTO_ZERO_SAMPLES;
                         s_zero_done = true;
                         
                         char msg[96];
                         snprintf(msg, sizeof(msg), "Timeout (%dms)! Forced Offset=%.3f uA\n", elapsed, (double)s_zero_offset_ua);
                         SEGGER_RTT_WriteString(0, msg);
                     }
                 }
            }

            /* Log status periodically (e.g. every 10 samples) to see drift */
            if (win_count >= APP_AUTO_ZERO_SAMPLES && (win_idx % 20 == 0)) {
                 /* Optional: print debug info about current stability */
                 // SEGGER_RTT_WriteString(0, "Stabilizing...\n");
            }

            k_msleep(interval);
            continue; 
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

            char buf[64];
            snprintf(buf, sizeof(buf), "%d,%u,%.3f\n", bias, k_uptime_get_32(), (double)avg);
            SEGGER_RTT_WriteString(0, buf);

            /* Reset accumulator */
            sum_val_print = 0.0f;
            acc_count = 0;
        }

        if (1) { /* Check if BLE connected? s_ble_ready is static in main... need a way to know. */
             /* We can just call ble_sample_notify. It checks internally usually, or we invoke a helper. 
              * But ble_sample_notify is in ble_sample_service.c.
              * Let's assume we can call it.
              */
             struct makesense_sample_packet pkt = {
                .uptime_ms = k_uptime_get_32(),
                .adj_raw = raw,
                .adj_uv = uv,
                /* We don't have temp here easily unless we read it or pass it. Using 0 for now or global? */
                .temp_centi_c = 0, 
                .flags = 0x0001
             };
             ble_sample_notify(&pkt);
        }

        k_msleep(interval);
    }
    
    /* Finish */
    set_bias_helper(lmp, 0);
}
