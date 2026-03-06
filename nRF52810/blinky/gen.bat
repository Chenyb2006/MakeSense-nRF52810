set PYTHONIOENCODING=utf8
set PYTHONUTF8=1
set ZEPHYR_BASE=C:\ncs\v3.2.1\zephyr
set ZEPHYR_SDK_INSTALL_DIR=C:\ncs\toolchains\66cdf9b75e\opt\zephyr-sdk
set PATH=C:\ncs\toolchains\66cdf9b75e\opt\bin;%PATH%
rmdir /s /q build
mkdir build
cd build
cmake.exe -GNinja -DBOARD=makesense_nrf52810 -S .. -B . > ..\gen.log 2>&1
