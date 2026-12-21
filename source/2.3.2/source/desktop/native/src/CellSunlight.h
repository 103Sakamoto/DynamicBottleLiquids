#pragma once
#include <algorithm>
#include <cstdint>

namespace nuka {
enum class CellSunlight { Default, UnshadowedInterior, Disabled };

constexpr CellSunlight ClassifyCellSunlight(std::uint16_t flags) noexcept {
    // Fallout 4 CELL/DATA flags. Show Sky by itself only changes visibility.
    constexpr std::uint16_t interior = 1u << 0;
    constexpr std::uint16_t skyLighting = 1u << 8;
    constexpr std::uint16_t sunlightShadows = 1u << 11;
    if (!(flags & interior) || (flags & sunlightShadows))
        return CellSunlight::Default;
    return (flags & skyLighting) ? CellSunlight::UnshadowedInterior : CellSunlight::Disabled;
}

constexpr float CellSunlightHDRGain(CellSunlight sunlight, float authoredGain) noexcept {
    const float gain = std::max(authoredGain, 0.f);
    if (sunlight == CellSunlight::Disabled)
        return 0.f;
    return (sunlight == CellSunlight::UnshadowedInterior) ? std::min(gain, 1.f) : gain;
}
}
