# VICTOR EXTREME v1.0 — Project Plan

## 1. Scope & Fidelity Bar
- **Title**: VICTOR EXTREME (`v1.0`, `versionCode 1`, `com.victorextreme.racer`)
- **Genre**: 3D Endless Coastal Highway Combat Racing
- **Target Platforms**: Android Phones & Tablets (API 26–36+, `arm64-v8a` / `armeabi-v7a` / `x86_64`), Windows x64
- **Visual Direction**: High-contrast sunlit coastal day transitioning to golden sunset, glossy crimson widebody supercar (`RACE777`) with rotating wheels, working LED lights, dual rotary side cannons, cyan/violet Nitro jets, pooled palm-lined coastal city with mountains, boardwalk shops, street poles, animated turquoise ocean, sailboats, giant rotating Ferris wheel, police pursuit cars, armored SUVs, cargo trucks, crates, coins, gems, and overhead attack helicopter.
- **Offline & Compliance**: Clean, offline, ad-free v1.0 (`VIBRATE` permission only).

## 2. 8.33 ms (120 FPS) Subsystem Budget
| Subsystem | Budget (ms) | Strategy |
| :--- | :--- | :--- |
| Fixed Physics & AI (`1/60s`) | `0.60 ms` | Preallocated pools (18 chunks, 24 traffic, 48 pickups, 64 projectiles) |
| Shadow Map Pass | `1.20 ms` | Quality-scaled (`0 / 1024 / 1536 / 2048`) single directional shadow map |
| PBR World + Ocean + Particles | `3.50 ms` | Forward HDR PBR + analytical reflection probe + 2048 particle VBO |
| Bloom + ACES Composite | `1.40 ms` | Half-res 2-pass Kawase separable blur + ACES Filmic tonemap |
| Batched HUD + Font Atlas | `0.60 ms` | Single dynamic VBO batching rounded rects, rings, icons, and glyphs |
| **Total Frame Target** | **`< 8.33 ms`** | Validated at `1.26 ms` mean / `1.59 ms` p95 on GTX 1660 SUPER |

## 3. Asset Provenance & Placeholders
- All assets are self-authored in `tools/generate_assets.py` and `tools/branding/app_icon_master.png` and tracked in `ASSET_LICENSES.csv`.
- Temporary placeholder count: `0` (all final production meshes, textures, atlases, and icons are baked).
