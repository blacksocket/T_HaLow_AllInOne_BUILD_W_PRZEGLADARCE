@echo off
setlocal
if "%~1"=="" (
  echo Sposob uruchomienia: backup_esp32s3_windows.bat COM5
  echo Zastap COM5 portem Twojej plytki.
  exit /b 1
)
python -m pip install -U esptool
if errorlevel 1 exit /b 1
python -m esptool --chip esp32s3 -p %1 -b 460800 read-flash 0 0x1000000 factory_esp32s3_backup_16mb.bin
if errorlevel 1 (
  echo Nie udalo sie wykonac kopii! NIE wgrywaj nowego firmware.
  exit /b 1
)
echo Kopia zostala zapisana: factory_esp32s3_backup_16mb.bin
