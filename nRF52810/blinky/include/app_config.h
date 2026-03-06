/*
 * app_config.h
 * 全局参数配置文件 (Centralized Configuration)
 * 方便用户快速修改常用参数
 */

#ifndef APP_CONFIG_H_
#define APP_CONFIG_H_

/* ==============================================
 * 1. 自动调零配置 (Auto-Zero / Tare)
 * ============================================== */
/* 
 * 设为 1 开启自动调零：上电后前几秒自动计算底噪并扣除
 * 设为 0 关闭自动调零：直接显示原始读数 (调试悬空噪声时建议关闭)
 */
#define APP_ENABLE_AUTO_ZERO       1

/* 调零使用的样本数（同时也作为稳定窗口长度，推荐50-100） */
#define APP_AUTO_ZERO_SAMPLES      50
/* 稳定阈值 (uA)：在窗口内 最大值-最小值 < 此阈值 时，认为稳定可调零 */
#define APP_AUTO_ZERO_STABLE_THRESHOLD_UA  0.02f
/* 调零超时时间 (毫秒)：超过此时间强制调零或放弃 */
#define APP_AUTO_ZERO_TIMEOUT_MS   10000


/* ==============================================
 * 2. 采样与频率配置 (Sampling)
 * ============================================== */
/* 
 * 采样间隔 (毫秒)
 * 10ms -> 100Hz (每秒100次)
 * 20ms -> 50Hz
 * 50ms -> 20Hz
 */
#define APP_SAMPLE_INTERVAL_MS     10

/* 
 * 单次测量循环的总时长 (毫秒)
 * 这里的 5000 表示每 5秒 打包做一次循环逻辑 (实际是连续采样的)
 */
#define APP_LOOP_DURATION_MS       5000

/* 
 * 每个循环的样本数 (自动计算，不要手动改)
 * 例如 5000 / 10 = 500 个样本
 */
#define APP_SAMPLES_PER_LOOP       (APP_LOOP_DURATION_MS / APP_SAMPLE_INTERVAL_MS)


/* ==============================================
 * 3. 传感器硬件参数 (LMP91000 AFE)
 * ============================================== */
/* 
 * TIA 增益电阻 (决定灵敏度)
 * 可选值:
 * LMP91000_TIACN_GAIN_EXT    (外部电阻)
 * LMP91000_TIACN_GAIN_2K75   (2.75 kOhm)
 * LMP91000_TIACN_GAIN_3K5    (3.5 kOhm)
 * LMP91000_TIACN_GAIN_7K     (7 kOhm) - 当前默认
 * LMP91000_TIACN_GAIN_14K    (14 kOhm)
 * LMP91000_TIACN_GAIN_35K    (35 kOhm)
 * LMP91000_TIACN_GAIN_120K   (120 kOhm)
 * LMP91000_TIACN_GAIN_350K   (350 kOhm)
 */
#define APP_LMP_GAIN               LMP91000_TIACN_GAIN_7K

/* 
 * 偏置电压 (Bias Voltage) 单位: mV
 * 设为 0 表示零偏置 (0V)
 * 设为 -200 表示 -200mV
 */
#define APP_LMP_BIAS_MV            100


/* ==============================================
 * 4. 算法与稳定性参数 (Algorithm Tuning)
 * ============================================== */

/* --- 信号稳定性判断 --- */
/* 稳定判定窗口时间 (毫秒) */
#define APP_STABLE_WINDOW_MS       500
/* 需要连续通过几个窗口才算稳定 */
#define APP_REQUIRED_STABLE_WINDOWS 5
/* 稳定阈值 (微伏 uV)，波动小于此值认为稳定 */
#define APP_STABLE_SPAN_UV         100 

/* --- 温度检测阶段 --- */
/* 等待温度稳定的最长超时 (毫秒) */
#define APP_TEMP_SETTLE_TIMEOUT_MS 15000
/* 温度稳定阈值 (厘摄氏度, 20 = 0.20度) */
#define APP_TEMP_STABLE_SPAN_CENTI_C 20 
/* 温度采样等待时间 (毫秒) */
#define APP_TEMP_PERIOD_MS         50
/* 连续稳定窗口数 */
#define APP_REQUIRED_TEMP_STABLE_WINDOWS 3

/* --- 模式切换恢复 --- */
/* 测温结束后等待电极恢复的时间 (毫秒) */
#define APP_POST_TEMP_SETTLE_MS    2000
/* 恢复期间丢弃的样本数 (防止脏数据) */
/* 恢复期间丢弃的样本数 (防止脏数据) */
#define APP_POST_TEMP_DISCARD_SAMPLES 50


/* ==============================================
 * 5. 其他补充参数 (Misc)
 * ============================================== */
/* 单次 ADS 读取超时时间 (毫秒) */
#define APP_ADS_READ_TIMEOUT_MS    100
/* 通道采样节拍 (毫秒) - 用于非连续模式下的简单延时 */
#define APP_CH_TICK_MS             10
/* RTT 日志输出间隔 (毫秒) */
#define APP_RTT_INTERVAL_MS        5000

/* 温度检测窗口 (毫秒) - 通常与稳定窗口一致 */
#define APP_TEMP_WINDOW_MS         APP_STABLE_WINDOW_MS
/* 温度平均持续时间 (毫秒) */
#define APP_TEMP_AVG_DURATION_MS   3000

/* 旧版一次性去零参数 (目前主要用 Sense Task 里的自动调零，这部分可保留防报错) */
#define APP_ZERO_DURATION_MS       3000
#define APP_ZERO_PERIOD_MS         10


#endif /* APP_CONFIG_H_ */
