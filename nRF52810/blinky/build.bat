@echo off
set PYTHONIOENCODING=utf8
set PYTHONUTF8=1
set ZEPHYR_BASE=C:\ncs\v3.2.1\zephyr
set ZEPHYR_TOOLCHAIN_VARIANT=gnuarmemb
set GNUARMEMB_TOOLCHAIN_PATH=C:\PROGRA~2\ARMGNU~1\14EFD8~1.2RE
set PATH=C:\ncs\toolchains\66cdf9b75e\opt\bin;%PATH%

echo [1/3] Copying to safe directory to avoid OneDrive/Unicode path issues...
rmdir /s /q C:\MakeSenseTempBuild 2>nul
mkdir C:\MakeSenseTempBuild
xcopy /e /i /q /y . C:\MakeSenseTempBuild\ >nul

cd /d C:\MakeSenseTempBuild
echo [2/3] Generating CMake build system...
mkdir build
cd build
cmake.exe -GNinja -DBOARD=makesense_nrf52810 -S .. -B .
if errorlevel 1 (
    echo CMake generation failed!
    exit /b 1
)

echo [3/3] Compiling firmware using Ninja...
ninja.exe
if errorlevel 1 (
    echo Compilation failed!
    exit /b 1
)

echo Copying compiled hex back to project folder...
cd /d "%~dp0"
if not exist build\zephyr mkdir build\zephyr
copy C:\MakeSenseTempBuild\build\zephyr\zephyr.hex build\zephyr\zephyr.hex >nul
if exist build\zephyr\zephyr.hex echo Build successfully completed! hex file is at build\zephyr\zephyr.hex
