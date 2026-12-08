@echo off
cd /d "%~dp0"
if not exist "releases\VictorExtreme-v1.0-release.apk" (
    echo Building VICTOR EXTREME APK first...
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\build_all.ps1"
    if errorlevel 1 (
        pause
        exit /b 1
    )
)
powershell -NonInteractive -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\launch_android.ps1"
if errorlevel 1 pause
