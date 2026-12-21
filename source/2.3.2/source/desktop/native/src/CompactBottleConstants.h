#pragma once
#include "Simulation.h"
#include <cstring>

namespace nuka {
inline constexpr std::size_t CompactBottleBytes=sizeof(Constants)-sizeof(Constants::bubbles)-
    sizeof(Constants::bubbleGroups)-sizeof(Constants::bubbleShape);
static_assert(CompactBottleBytes==2672);
static_assert(offsetof(Constants,bubbles)==480);
static_assert(offsetof(Constants,bubbleCount)==4576);
static_assert(offsetof(Constants,bubbleGroups)==5184);
static_assert(offsetof(Constants,wetFilm)==5696);
static_assert(offsetof(Constants,bubbleShape)==6896);
static_assert(offsetof(Constants,liquidGradient)==10992);

inline bool CompactBottleEligible(const Constants& constants){return constants.bubbleCount==0;}

inline void PackCompactBottle(const Constants& constants,void* destination){
    const auto* source=reinterpret_cast<const std::byte*>(&constants);
    auto* output=static_cast<std::byte*>(destination);
    const auto copy=[&](std::size_t begin,std::size_t end){
        const auto size=end-begin;
        std::memcpy(output,source+begin,size);
        output+=size;
    };
    copy(0,offsetof(Constants,bubbles));
    copy(offsetof(Constants,bubbleCount),offsetof(Constants,bubbleGroups));
    copy(offsetof(Constants,wetFilm),offsetof(Constants,bubbleShape));
    copy(offsetof(Constants,liquidGradient),sizeof(Constants));
}
}
