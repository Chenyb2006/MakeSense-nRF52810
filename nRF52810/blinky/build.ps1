$env:PATH = "C:\ncs\toolchains\66cdf9b75e\opt\bin;C:\ncs\toolchains\66cdf9b75e\opt\bin\Scripts;C:\ncs\toolchains\66cdf9b75e\opt\gnuarmemb\bin;" + $env:PATH
$env:ZEPHYR_TOOLCHAIN_VARIANT = "gnuarmemb"
$env:GNUARMEMB_TOOLCHAIN_PATH = "C:\ncs\toolchains\66cdf9b75e\opt\gnuarmemb"
Set-Location "C:\MakeSense\nRF52810\blinky\build"
& "C:\ncs\toolchains\66cdf9b75e\opt\bin\ninja.exe"
