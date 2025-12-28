ADS1220 Lightweight library
===========================

Overview
--------
This is a lightweight, application-level ADS1220 driver intended for use
in Zephyr projects. It performs an automatic internal offset calibration on
initialization (default 32 samples) and returns both raw ADC code and
voltage in microvolts (µV).

Usage
-----
- Include `include/ads1220.h` and link `src/lib/ads1220/ads1220.c` into your build.
- Provide a populated `struct ads1220_config` with `spi` and optionally `drdy`.

Calibration
-----------
The default calibration performed during `ads1220_init()` shorts the
inputs to the internal mid-rail and measures offset. The result is printed
via Zephyr logging (RTT if configured).

Notes
-----
- CS on your board may be tied to GND (always selected). The library supports
  optional `cs` gpio if available in DT.
- The library does NOT persist calibration across reboots by default.
