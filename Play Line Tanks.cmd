@echo off
setlocal
set "GAME=%~dp0build\LineTanks\line-tanks.exe"
if exist "%GAME%" if exist "%~dp0build\LineTanks\Qt6Core.dll" (
    start "" /D "%~dp0build\LineTanks" "%GAME%"
    exit /b
)
echo Run build.ps1 from PowerShell to build Line Tanks.
pause
