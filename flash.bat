@echo off
REM Builds and flashes the I2C scanner to the ESP32-C3 on COM3, then shows the results. Ctrl+C to quit.
cd /d "%~dp0"
"%USERPROFILE%\.platformio\penv\Scripts\pio.exe" run -t upload -t monitor
pause
