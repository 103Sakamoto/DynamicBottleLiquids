# VR Liquid Plane Diagnostic 1 — 0.14.0.14

Temporary diagnostic test, not a confirmed fix. Retains VR Integration 1 rendering, shaders and meshes.
Only the stock NukaColaBottleFull.nif gets a 50% fill override. Other drinks retain their existing settings.
The DLL logs [DEBUG-vr-plane1] at most four times per second, capped at 240 samples per session: raw rotation, local/simulation up, liquid plane, fill, held/carry state and distance fades.

INSTALL
Disable the previous VR integration/probe mod and install this FULL archive separately. Keep the VR Address Library and F4SEVR enabled. Do not let another mod overwrite this DLL, shaders or test tuning.json. Do not install into desktop Fallout 4.

TEST (start promptly after the bottle first appears)
Use the stock full Nuka-Cola bottle with this package's mesh, nearby and alone.
1. Hold upright and still for 5 seconds.
2. Slowly rotate sideways; hold still for 5 seconds.
3. Turn upside down; hold still for 5 seconds.
4. Return upright; hold still for 5 seconds.
Record the sequence and send Documents/My Games/Fallout4VR/F4SE/DynamicBottleLiquids.log.
Check both eyes. If the liquid still sticks, retain the recording rather than changing settings mid-test.

VERIFICATION
MSVC Release compile succeeded. Loader test confirms this packaged bottle resolves to fill=0.5; 142 profiles and 11,360 simulation frames pass. The existing six regression tests passed during diagnostic preparation. Meshes/shaders are byte-identical to VR Integration 1.
Live headset behavior remains unverified. The temporary logging is intended for diagnosis, not performance measurement. Disable this test package to return to VR Integration 1 and its previous fill level.

Credits: Bruno Catani's VR integration plus current DynamicBottleLiquids development source. See LICENSE, THIRD_PARTY.md and licenses/. No binaries are uploaded to GitHub.
