@echo off
rem Double-click or run from cmd:  keep-touch.cmd [ip] [minutes]
set IP=%~1
if "%IP%"=="" set IP=192.168.0.162
set MIN=%~2
if "%MIN%"=="" set MIN=4
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0keep-touch.ps1" -Ip %IP% -Minutes %MIN%
pause
