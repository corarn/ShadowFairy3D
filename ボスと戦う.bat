@echo off
rem Starts the game at the boss fight (skips the five stages). Builds it first when the exe does not exist yet.
cd /d "%~dp0"
if not exist "bin\Release\ShadowFairy3D.exe" (
    echo Building ShadowFairy3D. This takes about a minute...
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build.ps1" Release
)
if not exist "bin\Release\ShadowFairy3D.exe" (
    echo Build failed. See the messages above.
    pause
    exit /b 1
)
start "" "bin\Release\ShadowFairy3D.exe" --start boss
