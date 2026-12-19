@echo off
REM Builds and flashes the SPEAKER-ONLY test firmware to the ESP32-C3 on COM3, then opens the monitor. Ctrl+C to quit.
REM To go back to the normal firmware afterwards, run flash.bat.
cd /d "%~dp0"
"%USERPROFILE%\.platformio\penv\Scripts\pio.exe" run -e speaker-test -t upload -t monitor
pause
