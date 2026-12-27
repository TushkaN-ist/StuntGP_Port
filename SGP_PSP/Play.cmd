@echo off
python -B "%~dp0run.py" play
if errorlevel 1 pause
