ADS1220 轻量级使用说明（中文）
================================

概述
----
这是一个面向 Zephyr 应用的轻量级 ADS1220 库（非内核驱动），目标是提供：
- 简单的初始化接口（包含自动偏置校准）
- 阻塞式读取接口，直接返回原始 24-bit 码与换算后的微伏值（µV）
- 支持通过设备树指定 SPI 总线与可选 DRDY GPIO

文件位置
---------
- 头文件：docs/ADS1220_README.md（本文件）
- 库头：include/ads1220.h
- 实现：src/lib/ads1220/ads1220.c
- 示例集成：src/main.c（示例如何在项目中使用）

设备树要求（DT）
-----------------
- 在你的板级 DTS 中应有 `ads1220` 的 SPI 子节点，例如：

  &spi0 {
      ads1220: ads1220@0 {
          compatible = "makesense,ads1220";
          reg = <0>;
          spi-cpha; /* ADS1220 使用 SPI mode 1 */
          spi-max-frequency = <5000000>;
      };
  };

- 如果板上有独立的 DRDY 引脚（常见），可单独在 `zephyr,user` 或 board node 中声明：

  zephyr,user {
      ads1220-drdy-gpios = <&gpio0 20 GPIO_ACTIVE_LOW>;
  };

用法概览
---------
1. 在代码中包含头：

   #include <ads1220.h>

2. 构造 `ads1220_config` 并调用 `ads1220_lib_init()`：

   struct ads1220_dev *dev = NULL;
   struct ads1220_config cfg = {0};
   static const struct spi_dt_spec spi = SPI_DT_SPEC_GET(ADS1220_NODE, SPI_OP_MODE_MASTER | SPI_WORD_SET(8) | SPI_TRANSFER_MSB | SPI_MODE_CPHA, 0);
   cfg.spi = &spi;
   cfg.drdy = &ads1220_drdy; // 从 devicetree 获取的 gpio_dt_spec
   cfg.vref_uv = 2500000u; // 如果使用外部 2.5 V 参考，例如你的板子

   int rc = ads1220_lib_init(&dev, &cfg);
   if (rc != 0) { /* 处理错误 */ }

3. 读取一次样本（阻塞，等待 DRDY）

   int32_t raw, uv;
   rc = ads1220_lib_read_sample(dev, &raw, &uv, K_MSEC(500));
   if (rc == 0) {
       /* raw 为校准后（减去 offset）的码值，uv 为微伏 */
   }

API 参考
---------
- `int ads1220_lib_init(struct ads1220_dev **out_dev, const struct ads1220_config *cfg)`
  - 参数：指向 `ads1220_dev*` 的输出指针，以及 `ads1220_config`。
  - 行为：执行 reset、写入默认寄存器、执行一次自动偏置校准（默认 32 个样本）。如果校准失败会返回错误并不会把设备交给调用者。

- `int ads1220_lib_reset(struct ads1220_dev *dev)`
  - 执行软复位命令（RESET）并等待一个小延时。

- `int ads1220_lib_read_sample(struct ads1220_dev *dev, int32_t *raw_code, int32_t *voltage_uv, k_timeout_t timeout)`
  - 行为：发送 START 命令触发新一次转换，等待 DRDY（优先使用中断信号的 semaphore，超时则轮询），然后读 RDATA，返回校准后的值与换算后的 µV。

- `int ads1220_lib_calibrate(struct ads1220_dev *dev, size_t sample_count)`
  - 手工触发一次校准（如果你想在运行时重新校准）。默认库在初始化时自动执行一次校准（样本数 32，可通过参数调整）。注意：库默认不持久化校准结果。

实现细节与设计决定
--------------------
- 为了避免对内核堆（`k_malloc`）的依赖，库使用了一个静态 `ads1220_dev` 实例（单设备场景）。
- RDATA 使用 4 字节的 SPI 全双工事务读取（发送 RDATA + 3 个占位字节），这样能确保数据时钟完整输出。
- DRDY 等待逻辑：优先使用 GPIO 中断（回调 + semaphore），超时回退到快速轮询（50 µs 步长）以提高兼容性。
- 初始化失败时（例如 DRDY 超时或 SPI 通信出错），`ads1220_lib_init()` 会返回错误并清理已注册资源，调用者应据此决定是否进入采样循环。

构建与集成
--------------
- 确保在 `CMakeLists.txt` 中把 `include/` 添加到 include 路径，并把 `src/lib/ads1220/ads1220.c` 加入到 app 源文件列表（本仓库的修改已完成这一步）。
- 构建示例（PowerShell）：

  Remove-Item -Recurse -Force build
  west build --build-dir c:/MakeSense/nRF52810/blinky/build c:/MakeSense/nRF52810/blinky --pristine --board makesense_nrf52810/nrf52810 -- -DBOARD_ROOT=c:/makesense/nrf52810/blinky

调试建议
---------
- 如果看到恒定或漂移的值：
  - 检查 DRDY 引脚在上电或触发转换时是否会产生下降脉冲（`gpio_pin_get_dt()` 可在启动打印）。
  - 检查参考电压稳定性（对 µV 级测量影响巨大）。
  - 若怀疑漂移，可在主程序中周期性重校准或捕获 raw code 与 offset 值（库提供 `LOG_DBG` 诊断日志）。

已知改动记录
----------------
- 去掉了堆分配（静态实例）以适应无堆配置
- 修复了 RDATA 读取为 4 字节 transceive
- 改善了 DRDY 等待逻辑（semaphore + 轮询的回退策略）
- `ads1220_lib_init()` 在校准失败时返回错误（并清理已注册 callback），避免错误情况下继续采样
- 示例代码：`src/main.c` 中演示了如何传入 `vref_uv = 2500000u` 并按 5 秒频率读取样本

License & 注意
----------------
本实现为示例/工程级参考，请在产品发布前根据需要完成更多验证与错误处理。对于性能或持续采样需求，建议基于 Zephyr 驱动模型或 DMA 优化实现。

如需我把 README 转为英文或把示例复制进项目根 README，我也可以一并完成。

