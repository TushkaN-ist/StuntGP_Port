@echo off
cd /d "%~dp0" || exit /b 1
if not exist "site\game.js" if not exist "out\site\game.js" if exist "build.py" (
  python -B build.py
  if errorlevel 1 (
    pause
    exit /b 1
  )
)
python -B serve.py --open
if errorlevel 1 pause
