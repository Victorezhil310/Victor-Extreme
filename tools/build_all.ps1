# Reproducible Build Script for VICTOR EXTREME v1.0 (Windows + Android Debug/Release APK + Signed AAB)
param(
    [switch]$RegenerateAssets
)
$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot
Push-Location $Root

if ($RegenerateAssets) {
    Write-Host "=== Regenerating 3D meshes, PBR textures, font/UI atlases & Android icons ==="
    python "tools\generate_assets.py"
    if ($LASTEXITCODE -ne 0) { Pop-Location; exit $LASTEXITCODE }
}

Write-Host "=== 1. Building Windows Desktop x64 Release + Running Unit Tests ==="
$vcvars = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
$cmake = "$env:LOCALAPPDATA\Android\Sdk\cmake\3.22.1\bin\cmake.exe"
$ninja = "$env:LOCALAPPDATA\Android\Sdk\cmake\3.22.1\bin\ninja.exe"
$winCmd = "`"$vcvars`" && `"$cmake`" -S `"$Root`" -B `"$Root\build_win`" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_MAKE_PROGRAM=`"$ninja`" && `"$cmake`" --build `"$Root\build_win`""
cmd.exe /c $winCmd
if ($LASTEXITCODE -ne 0) { Pop-Location; exit $LASTEXITCODE }

& ".\build_win\VictorExtremeTests.exe"
if ($LASTEXITCODE -ne 0) { Pop-Location; exit $LASTEXITCODE }

Write-Host "=== 2. Building Android Debug APK, Release APK, and Signed Release AAB (API 36) ==="
$env:JAVA_HOME = "C:\Program Files\Microsoft\jdk-21.0.11.10-hotspot"
$env:ANDROID_HOME = "$env:LOCALAPPDATA\Android\Sdk"
Push-Location "android"
& ".\gradlew.bat" assembleDebug assembleRelease bundleRelease --no-daemon
$gradleEc = $LASTEXITCODE
Pop-Location
if ($gradleEc -ne 0) { Pop-Location; exit $gradleEc }

New-Item -ItemType Directory -Force -Path "releases" | Out-Null
Copy-Item -Force "android\app\build\outputs\apk\debug\app-debug.apk" "releases\VictorExtreme-v1.0-debug.apk"
Copy-Item -Force "android\app\build\outputs\apk\release\app-release.apk" "releases\VictorExtreme-v1.0-release.apk"
Copy-Item -Force "android\app\build\outputs\bundle\release\app-release.aab" "releases\VictorExtreme-v1.0-release.aab"
Copy-Item -Force "build_win\VictorExtreme.exe" "releases\VictorExtreme-v1.0-win64.exe"

Write-Host "=== Build Complete! Release outputs staged in $Root\releases ==="
Get-ChildItem "releases" | Format-Table Name, Length, LastWriteTime
Pop-Location
