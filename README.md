# DI2AimScale

This mod aims to fix the ADS sensitivity option within Dead Island 2.
Sensitivity and optional scoped FOV are supported.

## Install

Put `DI2AimScale.asi` in `C:\path\to\game\DeadIsland\Binaries\Win64`. Keep `DI2AimScale.ini` beside it or let the mod create one on first launch. The log goes in the same folder.

In **Controls**, use **ADS MULTIPLIER [MOD]**. `1.0` keeps your normal mouse sensitivity and `0.5` halves it while aiming. The **Field of View** tooltip in Display shows an estimate of your horizontal hipfire FOV at the current window size.

## Settings

| INI key | Default | What it does |
| --- | --- | --- |
| `ADSFOV` | `0` | Scoped FOV in degrees. Use `0` for the game's own zoom or set a value from `5` to `170`. |
| `SmoothADS` | `true` | Ease sensitivity and FOV in and out. Set to `false` for instant changes. |
| `ADSZoomInMs`, `ADSZoomOutMs` | `180` each | Fallback durations until the mod measures a full transition for that weapon in the current session. Set either to `0` for an instant change in that direction. |
| `Debug` | `false` | Log sensitivity, FOV, and ADS timing details. |
| `Enabled` | `true` | Enable the mod on startup. |

Save the INI while the game is open to reload settings in about a second. FOV updates during the current aim, and timing changes apply on the next transition. Restart the game after changing `Enabled`.

## Build

Use an x64 Visual Studio Native Tools prompt with MSVC, CMake 3.21+, Ninja, and Git. The project uses C++23 and fetches MinHook v1.3.4.

```bat
cmake --preset x64-release -DSDK_ROOT="C:/path/to/SDK/4.25.0-1243375+++depot+dev+unreal+UE_MS-DeadIsland/CppSDK"
cmake --build --preset release
```

The build produces `build/x64-release/DI2AimScale.asi`. Use the `x64-debug` configure preset and the `debug` build preset for a debug build. For a local MinHook checkout, pass `-DFETCHCONTENT_SOURCE_DIR_MINHOOK="C:/path/to/minhook"`.

Supply a Dumper-7 SDK to build from source. CMake picks up a single SDK in an adjacent `_SDK` folder automatically. If you have several dumps, specify `SDK_ROOT`.

The same ASI locates the engine addresses at launch on compatible game builds and resolves the sensitivity property by name. If the signatures fail to match, it leaves the game unmodified. Updates that change engine layouts or signatures can still require a mod update.
