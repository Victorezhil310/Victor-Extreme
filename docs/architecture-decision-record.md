# Architecture Decision Record — VICTOR EXTREME v1.0

## Decision: Native C++20 / OpenGL ES 3.2 Engine + Gradle Build (`com.victorextreme.racer`)

### Context
The prior workspace state contained a Win64-only Unreal Engine 5.8 template (`CoastalCombatRacer`) missing Epic's optional Android platform binaries (`Engine/Binaries/Android` absent, causing UE Android builds to fail) alongside a 2D HTML5 web prototype (`web/`). The user explicitly rejected web/cartoon prototypes and requested a native offline `.aab` v1.0 matching the supplied 3D coastal combat racer reference artwork.

### Decision
1. **Shared Cross-Platform C++20 Core (`src/core`, `src/render`, `src/game`)**:
   - Single codebase compiling cleanly for Android NDK 28.2 (`arm64-v8a`, `armeabi-v7a`, `x86_64`, 16 KB ELF page-aligned) and Windows x64 (`MSVC 14.44`).
   - OpenGL ES 3.2 (Android) and OpenGL 3.3 Core (Windows) share unified GLSL shaders, HDR FBO + Bloom + ACES tone mapping, real-time shadow mapping, animated wave-normal ocean shading, and a batched 2D SDF HUD/font renderer.
   - Pre-baked binary `.vxmesh` and RLE `.vxtex` assets keep APK/AAB size under ~9.5 MB with fast startup and zero runtime mesh-allocation spikes.
2. **Android Packaging & Compliance**:
   - Gradle 8.14.7 + AGP 8.13.2 targeting **Android 16 (`targetSdk 36`, `compileSdk 36`, `minSdk 26`)**.
   - Offline ad-free manifest (`android.permission.VIBRATE` only, `allowBackup="false"`, `sensorLandscape`, notch cutout `shortEdges`).
3. **Persistence & Audio**:
   - CRC32-protected binary save file with atomic write + `.bak` automatic self-healing (`SaveSystem`).
   - Procedural 44.1 kHz stereo audio synthesizer (`AudioSynth`) driving V8 RPM harmonics, Nitro jet roar, tire screech, helicopter rotor spatialization, weapon/explosion SFX, and 136 BPM synthwave music via AAudio (Android) and waveOut (Windows).
