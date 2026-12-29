@echo off
rem Builds the Android app into "Android app" next to this folder (tools\build_android.py).
cd /d "%~dp0"
set "PY=.venv\Scripts\python.exe"
if not exist "%PY%" (
  echo Run "Update everything.cmd" once first.
  pause
  exit /b 1
)
"%PY%" -I tools\build_android.py
echo.
pause
