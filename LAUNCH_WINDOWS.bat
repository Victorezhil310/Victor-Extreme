@echo off
cd /d "%~dp0"
if not exist "releases\VictorExtreme-v1.0-win64.exe" (
    echo Building VICTOR EXTREME first...
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\build_all.ps1"
    if errorlevel 1 (
        pause
        exit /b 1
    )
)
start "" "%~dp0releases\VictorExtreme-v1.0-win64.exe"
