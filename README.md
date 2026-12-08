# VICTOR EXTREME (Version 1.0)

**VICTOR EXTREME** is a native 3D endless coastal highway combat-racing game for Android (phones & tablets) and Windows x64, built on a shared C++20 / OpenGL ES 3.2 PBR rendering, physics, combat, and procedural audio engine.

## Features

- **Realistic 3D Coastal Environment**: Endless 4-lane asphalt highway with pooled modular road chunks, normal/roughness tire-wear PBR surface, street light poles, swaying tropical palm trees, coastal boardwalk shops, downtown skyscrapers, distant coastal mountains, sandy beach with umbrellas, animated turquoise ocean waves, sailboats, and a giant rotating coastal Ferris wheel.
- **High-Detail Player Supercar**: Sculpted crimson widebody supercar (`RACE777`) with rotating alloy wheels, front steering angle, suspension motion, body roll/pitch, glowing LED taillights/headlights, dual side rotary cannons with muzzle flashes & tracer rounds, and cyan/violet Nitro (`N2O`) exhaust plumes with road underglow.
- **Dynamic Traffic & Attack Helicopter Combat**:
  - Fair 4-lane traffic spawning (at least one escape lane guaranteed) featuring metallic sedans, cargo trucks, flashing red/blue police interceptors, armored tactical SUVs, and destructible crates.
  - Overhead gunship helicopter that patrols, swoops down, telegraphs a lane-lock targeting laser, and fires strafing volleys for players to swerve past (`CHOPPER EVADED`) or shoot down.
- **Scoring & 5-Second Progression**:
  - Displays **Current Score**, **Highest Score**, **Current Speed (KM/H)**, **Race Time**, **Distance**, **Combo**, **Coins**, **Gems**, and **Hull Hearts**.
  - Every 5 seconds increases the score multiplier and traffic/speed intensity across balanced endless tiers.
- **Mobile & Desktop Controls**:
  - Selectable steering modes in Settings: **Touch Buttons**, **Swipe**, or **Accelerometer Tilt** (plus keyboard `A/D` or `Arrows`, `F`/`Ctrl` Fire, `Shift` Nitro, `S`/`Down` Brake, `P` Pause).
- **100% Offline & Privacy-First**:
  - Zero advertisements, zero analytics SDKs, zero tracking, and zero internet permissions required.
  - Persistent CRC32-verified local save data with automatic backup self-healing (`victor_extreme_save.dat` + `.bak`).

## Android Application Metadata

- **Application Name**: `VICTOR EXTREME`
- **Package Identifier**: `com.victorextreme.racer`
- **Version Name / Code**: `1.0` / `1`
- **Min SDK / Target SDK / Compile SDK**: `26` / `36` / `36` (Android 16)
- **ABIs**: `arm64-v8a`, `armeabi-v7a`, `x86_64` (16 KB ELF page-aligned)
- **Permissions**: `android.permission.VIBRATE` only

## Requirements

- **Android Build**:
  - JDK 21 (`JAVA_HOME`)
  - Android SDK (`compileSdk 36`, `build-tools 36.0.0`, `cmake 3.22.1`, `ndk 28.2.13676358`)
  - Gradle 8.14.7 (`android/gradlew.bat`)
- **Windows Desktop Build**:
  - Visual Studio 2022 MSVC (`x64`) + Windows 10/11 SDK + CMake 3.22+ + Ninja
- **Asset Generation (optional, pre-baked in `assets/`)**:
  - Python 3.10+ with `numpy` and `Pillow`

## Quick Launch

- **Windows**: Double-click `LAUNCH_WINDOWS.bat` (or `releases/VictorExtreme-v1.0-win64.exe`).
- **Android (Phone or AVD Emulator)**: Double-click `LAUNCH_ANDROID.bat` or run `.\tools\launch_android.ps1` (installs and starts `com.victorextreme.racer/.MainActivity`).

## Setup & Build Instructions

### 1. Reproducible Full Build (Windows + Android Debug/Release APK + Signed AAB)
```powershell
.\tools\build_all.ps1
```
To regenerate procedural `.vxmesh` / `.vxtex` assets and icons beforehand:
```powershell
.\tools\build_all.ps1 -RegenerateAssets
```

### 2. Android Signing Configuration
Keep your signing keystore strictly outside version control. Configure either environment variables:
```powershell
$env:VX_KEYSTORE_PATH = "D:\path\to\release.jks"
$env:VX_KEYSTORE_PASS = "..."
$env:VX_KEY_ALIAS     = "victorextreme"
$env:VX_KEY_PASS      = "..."
```
or a local untracked `D:/extreme/_keystore/signing.properties` file (`storeFile`, `storePassword`, `keyAlias`, `keyPassword`), then build via:
```powershell
cd android
.\gradlew.bat assembleDebug assembleRelease bundleRelease
```

Outputs:
- Debug APK: `android/app/build/outputs/apk/debug/app-debug.apk`
- Release APK: `android/app/build/outputs/apk/release/app-release.apk`
- Signed App Bundle: `android/app/build/outputs/bundle/release/app-release.aab`
- Windows Desktop: `build_win/VictorExtreme.exe` & `build_win/VictorExtremeTests.exe`

## Repository Structure

- `src/core/`: Math, platform abstraction, CRC32 atomic save system, synthesized stereo audio engine
- `src/render/`: Unified OpenGL ES 3.2 / OpenGL 3.3 Core PBR + shadow-mapped + bloom + animated ocean + HUD renderer
- `src/game/`: Endless pooled highway, vehicle physics, traffic AI, attack helicopter, 5s progression, HUD & menus
- `src/platform/android/`: NativeActivity + EGL + AAudio + ASensorManager + JNI bridge
- `src/platform/windows/`: Win32 + WGL + waveOut desktop & automated test runner
- `android/`: Gradle project (`com.victorextreme.racer`, API 36)
- `assets/`: Pre-baked binary 3D meshes (`meshes/*.vxmesh`) and PBR/UI textures (`textures/*.vxtex`)
- `tests/`: Automated C++20 unit & determinism test suite
- `docs/`: Architecture decision record, project plan, test report, and Play Store release checklist
