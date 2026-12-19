@echo off
REM Shows the I2C scan results from the ESP32-C3 (scanner firmware must already be flashed). Ctrl+C to quit.
cd /d "%~dp0"
"%USERPROFILE%\.platformio\penv\Scripts\pio.exe" device monitor
