# Dynamic Bottle Liquids

Moving liquid, sloshing, carbonation and shaking bubbles, surface foam, wet inner glass, and scene refraction for supported Fallout 4 bottles.

**[Download the mod from Nexus Mods](https://www.nexusmods.com/fallout4/mods/110181?tab=files).** Runtime installers, compiled binaries, bottle meshes, and gallery images are distributed on Nexus Mods. This GitHub repository hosts source code, documentation, issue tracking, and standalone DBL Patcher releases.

## Version 2.3.2

**[Latest release notes (`v2.3.2`)](https://github.com/103Sakamoto/DynamicBottleLiquids/releases/tag/v2.3.2)** · **[Browse 2.3.2 source and build notes](source/2.3.2)** · **[Download installer on Nexus Mods](https://www.nexusmods.com/fallout4/mods/110181?tab=files)**

### Desktop (OG 1.10.163 / NG 1.10.984 / AE 1.11.240)

- **Upscaling compatibility (Community Shaders & Doodlum's `Upscaling.dll` / DLSS / FSR):**
  - Fixed floating, shrunk, or offset composed bottles (empty, held, and IAF drinking bottles) at non-native DLSS/FSR render scales by composing optical MRTs at native `RenderSize` before pre-HDR upscalers resolve.
  - Fixed the startup crash alongside Doodlum's standalone `Upscaling.dll` by deferring the `DrawWorld::Imagespace` hook to `kPostPostLoad` and cleanly chaining existing detours while preserving `DrawWorld* self`.
  - Retains regional compute composition, HDR/HDRCS idempotent fallback hooks, and a post-upscale remap fallback in `OpticalCompose`.
- **Calmer, more natural surface waves (Desktop & VR):**
  - Re-tuned cavity-scaled wave height, slosh oscillation, and settling decay (FO4 `3.35/9.5` speed reference + Skyrim Alto Wine `7.0366/9.8622` amplitude/settling reference).
  - Added Skyrim's `restWorldThreshold=0.1` quiet-tail smooth ramp-down to exact zero (`0.2s` grace + `0.4s` smoothstep fade) across waves, fine ripples, and slosh.
  - Switched reflection ripples to Skyrim's `1/72` spatial scale and linear cavity-height-proportional envelope.
- **Major CPU & GPU performance optimizations:**
  - 64-slice exact interval-culled volume solver with 4-wide SIMD wave evaluation, compact `WaveBasis`, 2D tangent-basis foam relaxation, and deep-underwater carbonation wave skip.
  - Lower per-bottle overhead via `CopyLiveConstants`, `SimulateInto`, cached mirror/cold checks, trimmed `RegionComposer` state, `ShieldDirect` allocation skip, gated condensation/ALU hash, raymarch surface-band skip, closed-form surface normal, zero-shift forward fetch gate, and precomputed `SimulationToMesh`.
- **Stability & visual fixes:** HDR-compose failure isolation, `DrawIndexed` backoff/rollback, `Tuning` mutex/shutdown safety, `GodrayShield` `s0` sampler and clear-glass mask fixes, zero-refraction border warp fix, upscaled forward `ActiveBounds`, `condensationSlope` distance fix, uniform quad derivatives, and case-insensitive tuning.
- Retains vanilla Molotov support, God-ray protection for grabbed filled bottles, indoor sunlight lighting, and selectable desktop settings UI options (installed separately).

### Fallout 4 VR (1.2.72)

- **Crash & safety hardening:** Havok-TLS deferred releases for all retired geometry and grabbed bottles, CRT-exit cleanup guards, save-load record drain, atomic draw-table routing, thread-local busy flag, mutex protection around `NativeOptics`, validated capture state, and isolated HDR failures.
- **Desktop 2.3.2 feature & performance parity:** 3-mode calm cavity-scaled surface waves with quiet-tail cutoff and Skyrim `1/72` linear ripples, 64-slice SIMD liquid solver, 1280 scene bubble budget, IAF drinking sessions, cold-bottle condensation droplets, cached `FrostQueue`/depth SRVs, fixed inventory preview optics and zero-refraction border warp, and stereo cylinder/zero-wave shaders.

### New optional FOMOD compatibility patches (Desktop & VR)

- **Molotov Cocktail Replacer (1K - 2K)** — https://www.nexusmods.com/fallout4/mods/112435
- **Purified and Dirty Water Bottle Replacer (1K - 2K)** — https://www.nexusmods.com/fallout4/mods/112613
- **Stories from Nuka-World** (7 custom Nuka-Cola bottles + 2 MSWP material rules for Lemon and Lime) — https://www.nexusmods.com/fallout4/mods/112451

## Requirements and installation

| Runtime | Supported executable versions |
|---|---|
| Desktop Fallout 4 | 1.10.163, 1.10.984, 1.11.240 |
| Fallout 4 VR | 1.2.72 |

Use matching F4SE/F4SEVR, the Address Library for your executable, and the Microsoft Visual C++ x64 runtime. Select one runtime in the MO2/Vortex installer and only compatibility patches for mods you have installed. Original bottle mods remain required. Choose vanilla bottles if you do not use a Nuka-Cola replacer, and let the selected DBL assets win conflicts.

When upgrading, replace older DBL core/patch packages and disable superseded test overlays. Keep your **`UserSettings`** folder and any custom `DynamicBottleLiquids.ini`. Existing overrides take priority over new factory defaults.

Supported optional compatibility patches include:

- **Nuka-Cola replacers:** Novelty-Nuka Redux, The Nuka Project, Nuka-Cola Classic, F4NV - Neo Classic Nuka Cola, Oppressor's Nuka-Cola Project (4K) - Complete Edition (BOS Support)
- **Other vanilla replacers:** The Vim Project, Beer Bottles Retextured, Fallout 3 Style Whiskey *(Desktop)*, Molotov Cocktail Replacer (1K - 2K)
- **New drinks:** Star Size Sunset Sarsaparilla - A Soda Mod, Atomic Shine - A Nuka-Shine Mod, Vintage Nukas - Powerful New Sodas, Wasteland Imports - new bottles, Modern Replacer - Nuka-Cola, Doctor Quench Soda Company 2022 *(Desktop)*, Soda Heaven *(Desktop)*, Palmetto Imports - Sunset Sarsaparilla Collection *(Desktop)*, Stories from Nuka-World
- **Purified water replacers:** Arrowhead Modern Water Bottle *(Desktop)*, Nestle Modern Water Bottle Replacer *(Desktop)*, Fiji Water Bottle *(Desktop)*, Aquafina Modern Clear Water Bottle *(Desktop)*, Purified and Dirty Water Bottle Replacer (1K - 2K)

IAF bottle props are supported where supplied by the core or selected patch. IAF itself is not bundled and is not required for world bottles.

## Desktop settings interface

Choose one desktop UI option in the Nexus installer. Install the chosen framework separately for your game runtime:

- **No in-game UI** — Uses saved settings and `DynamicBottleLiquids.ini`. Bottle effects work without a UI framework.
- **Fusion Framework 1.x** — Supports Old Gen and Anniversary Edition. Open Fusion Settings → Script Extender → Dynamic Bottle Liquids, or press **Ctrl+F7**. [Download on Nexus Mods](https://www.nexusmods.com/fallout4/mods/111399?tab=files)
- **F4SE Menu Framework** — Opens Dynamic Bottle Liquids / Settings. [Download on Nexus Mods](https://www.nexusmods.com/fallout4/mods/105090?tab=files)
- **Dear Modding UI** — Opens Dynamic Bottle Liquids / DBL Appearance. [Download on Nexus Mods](https://www.nexusmods.com/fallout4/mods/108874?tab=files)

**Ctrl+F8** toggles the passive performance overlay on the framework options. Pick up a supported bottle to edit its appearance. If the chosen host is unavailable or incompatible, DBL loads your saved settings.

Personal settings are stored in:

`Data/F4SE/Plugins/DynamicBottleLiquids/UserSettings/`

This folder stores appearance/group settings (`tuning.json`), shortcuts (`ui.json`), and logging preferences. Mod managers may redirect writes to their overwrite/output folder. Installers do not include personal settings.

## Logging and troubleshooting

**Basic** is the default logging mode. **Extensive** enables detailed diagnostic profiling and adds overhead. Change `[Logging] Mode=Basic` to `Mode=Extensive` in the logging INI and restart the game. A saved `UserSettings/DynamicBottleLiquids.ini` takes priority over the shipped `Data/F4SE/Plugins/DynamicBottleLiquids.ini`.

When reporting a problem, include the full DBL log, game/F4SE versions, relevant rendering mods or upscalers, and screenshots. For a crash, include the complete crash log. The log is normally under:

- Desktop: `Documents/My Games/Fallout4/F4SE/DynamicBottleLiquids.log`
- VR: `Documents/My Games/Fallout4VR/F4SE/DynamicBottleLiquids.log`

ENB multi-bottle refraction remains a known limitation. Automated build/configuration checks do not certify every executable, headset, or mod combination.

## DBL Patcher

The standalone bottle-authoring tool imports supported NIFs, prepares cavity profiles, and exports compatibility patches. Download [DBL Patcher 1.0](https://github.com/103Sakamoto/DynamicBottleLiquids/releases/tag/patcher-v1.0), read its [guide](tools/author_tool/README.md), or follow the [build instructions](tools/author_tool/BUILD-1.0.md). Extract the full Windows ZIP and keep `_internal` beside the executable.

## Credits

- **Bryant-21 and Fusion contributors** — [Fusion UI](https://github.com/Bryant-21/fusion-ui-fo4) and [Fusion Framework](https://github.com/Bryant-21/fusion-framework-fo4).
- **[brunocatani (Bruno Catani)](https://github.com/brunocatani)** — VR development and the [DynamicBottleLiquidsVR fallout4vr branch](https://github.com/brunocatani/DynamicBottleLiquidsVR/tree/fallout4vr) on which the VR integration builds.
- **[L0rns](https://forums.nexusmods.com/profile/86122018-l0rns/)** — testing and validation.
- The F4SE/F4SEVR and Address Library teams, CommonLib contributors, F4SE Menu Framework, Dear Modding UI, Dear ImGui, MinHook, spdlog, and nlohmann/json maintainers.
- The original bottle, drink, and animation mod authors for their assets and integrations.
- Valve's *Half-Life: Alyx* for inspiration.
- AI-assisted development, research, debugging, testing, and documentation, guided and reviewed by the mod author.

## Source and license

DBL project code uses the included [GNU GPL v3 license](LICENSE). Third-party software and game/mod assets retain their own licenses; DBL's license does not relicense those assets.

[Browse the 2.3.2 source and build notes](source/2.3.2). The repository-root build files describe an earlier release.