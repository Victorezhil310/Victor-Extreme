# Coastal Combat Racer

Unreal Engine 5.8 mobile racing project based on the installed Vehicle Advanced template.

## Current state

The C++ editor target builds. The project currently uses Unreal's Vehicle Basic test map and bundled sports-car vehicle. The coastal city, red weaponized supercar, police vehicles, helicopter, Ferris wheel, collectible models, combat effects, and final reference-matched UI art have not been integrated. This is an implementation foundation, not a finished recreation.

The HUD and combat systems are early gameplay code. Coin pickups must be authored with the `Coin` actor tag; weapon targets must use `Enemy`. External art, opponent spawning/AI, effects, audio, save-backed currency, Android packaging, and device performance testing remain outstanding.

## Controls

- Steer: template steering controls; on touch, use the left and right HUD controls.
- Fire: `F` or the on-screen Fire control.
- Nitro: `Left Shift` or the on-screen Boost control.
- Pause: `P` or tap the upper-left HUD control.
- Restart the current level: `R`.
- The vehicle accelerates automatically.

## Build

With Unreal Engine 5.8 installed:

```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" TP_VehicleAdvEditor Win64 Development "-Project=D:\extreme\CoastalCombatRacer\CoastalCombatRacer.uproject" -MaxParallelActions=1
```

Android packaging is not yet verified. Unreal Engine 5.8 requires Android SDK 35 and NDK r27c for its documented toolchain; the current machine has SDK 35 but NDK 28.2.13676358, so Unreal's Android platform validation currently reports the platform invalid.

## Licensing

See [ASSET_LICENSES.csv](ASSET_LICENSES.csv). No external asset packs have been downloaded or integrated.
