# Build Dynamic Bottle Liquids 2.3.2 for VR

Requires MSVC x64 (built with VS 2026 / MSVC 18), CMake 4.2+, Windows SDK/FXC, and the dependency versions in THIRD_PARTY.md.
Clone ArthurHub/CommonLibF4VR and checkout a6aae8915b2225ff28b83974e980c48c97eaafa7. Install the manifest with vcpkg using x64-windows-static-md. Provide nlohmann/json 3.12.0 headers separately.

Configure CMake with COMMON_LIB_F4VR_PATH, CMAKE_PREFIX_PATH pointing to vcpkg's x64-windows-static-md directory, NLOHMANN_JSON_INCLUDE_DIR and FXC_EXECUTABLE. Build DynamicBottleLiquids and build_tests in Release; run ctest -C Release --output-on-failure.

Tests use the bundled test-profiles directory and tests/ sources. No game assets are needed to run these tests.

This integration's CMake build is VR-only. The legacy xmake and standalone shader entry points intentionally refuse to run; use CMake to retain VR stereo defines and the preview shader. No post-build deployment is enabled.
