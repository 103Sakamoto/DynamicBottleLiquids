# 2.3.2 for Fallout 4 VR

- Hardened VR render-cache and shutdown safety (Havok-TLS deferred releases for all retired geometry and grabbed bottles, CRT-exit cleanup guards, save-load record drain, atomic draw-table routing, thread-local busy flag, mutex protection around NativeOptics, validated capture state, and isolated HDR composition failures).
- Brought Fallout 4 VR up to Desktop 2.3.2 feature and performance parity: 3-mode calm cavity-scaled surface waves with quiet-tail cutoff and Skyrim 1/72 linear reflection ripples, 64-slice SIMD liquid volume solver, 1280 scene bubble budget, IAF drinking sessions, cold-bottle condensation droplets, cached FrostQueue/depth SRVs, trimmed RegionComposer state, fixed inventory preview optics and zero-refraction border warp, and stereo cylinder/zero-wave shaders.

# 2.3.1 for Fallout 4 VR

- Defer release of retired render-cache geometry until the game task has a Havok allocator.

# 1.0.0 (unreleased corrections)

- Restored renderer initialization accidentally removed alongside a profiling call during release cleanup. Initialization completes before the draw hook is enabled, and success is logged.
- Removed the 26 `Meshes/props/nuka world/` meshes from the main package. The Nuka Project patch retains its own meshes.
- No changes to shader equations, frozen settings, or mesh contents.

# 1.0.0

- Consolidated the accepted 0.13.4.37 rendering behavior and current effective appearance settings.
- Removed tuning UI, hotkeys, JSON overrides, detailed profiling and unused legacy shaders/helpers.
- Retained lightweight startup, failure and operation-count logging.
- Added exact OG 1.10.163 and NG 1.10.984 runtime declarations alongside 1.11.240, using the pinned CommonLib runtime-specific address/layout accessors. OG/NG live testing remains outstanding.
- Preserved both native HDR colour formats, full-resolution refraction, regional composition, distance fading, foreground protection, bubbles and surface lighting.
- Preserved all main, Nuka Project and Vim Project mesh bytes from the accepted packages.

