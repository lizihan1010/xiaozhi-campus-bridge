@echo off
setlocal
cd /d "%~dp0"
set "TOOL=%~dp0.venv\Scripts\python.exe"
set "BACKUP=%~dp0esp32c3-original-4mb.bin"
if not exist "%TOOL%" (
  echo Missing project Python environment.
  pause
  exit /b 1
)
if exist "%BACKUP%" (
  echo Backup already exists. No file was overwritten:
  echo %BACKUP%
  pause
  exit /b 1
)
"%TOOL%" -m esptool --chip esp32c3 --port COM3 flash_id
if errorlevel 1 (
  echo Cannot identify the board on COM3. Close serial monitors and retry.
  pause
  exit /b 1
)
"%TOOL%" -m esptool --chip esp32c3 --port COM3 read_flash 0 0x400000 "%BACKUP%"
if errorlevel 1 (
  echo Backup failed. Do not flash the board.
  pause
  exit /b 1
)
certutil -hashfile "%BACKUP%" SHA256
echo Backup saved at:
echo %BACKUP%
pause
