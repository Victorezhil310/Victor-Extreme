# VICTOR EXTREME v1.0 — Google Play Release Checklist

- [x] **App Identity**: `VICTOR EXTREME`, Version Name `1.0`, Version Code `1`, Package `com.victorextreme.racer`
- [x] **Target API Compliance**: `compileSdk 36`, `targetSdk 36` (Android 16 — meets 2026 Google Play requirement), `minSdk 26`
- [x] **64-bit & 16 KB ELF Page Alignment**: `arm64-v8a` (+ `armeabi-v7a`, `x86_64`) verified `p_align = 0x4000` (16 KB)
- [x] **Signed App Bundle (`.aab`)**: `releases/VictorExtreme-v1.0-release.aab` signed with RSA-2048 upload keystore (`d:\extreme\_keystore\victor_extreme_release.jks`, kept outside repo)
- [x] **Debug & Release APKs**: `releases/VictorExtreme-v1.0-debug.apk` and `releases/VictorExtreme-v1.0-release.apk` generated and verified
- [x] **Icons & Splash Screen**: Adaptive icon + all mipmap densities (`mdpi`–`xxxhdpi`) + Play Store `512x512` icon + custom Android splash screen
- [x] **Privacy & Offline Compliance**: 100% offline, zero ads, zero analytics, zero `INTERNET` / `AD_ID` permissions (`VIBRATE` only)
- [ ] **Google Play Console Store Assets (Manual Upload)**: Upload `app-release.aab`, `512x512` icon, feature graphic, landscape screenshots, and declare "No data collected or shared" in Data Safety form + enroll in Play App Signing
- [ ] **GitLab Push**: Push source repository once user provides the GitLab remote URL
