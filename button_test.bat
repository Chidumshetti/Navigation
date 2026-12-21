@echo off
REM Builds and flashes the navigation button test firmware, then opens the serial monitor.
REM Wiring: GPIO 6 -> normally-open push button -> GND
cd /d "%~dp0"
"%USERPROFILE%\.platformio\penv\Scripts\pio.exe" run -e button-test -t upload -t monitor
pause
