#pragma once
#include "CompactBottleConstants.h"

namespace nuka {
inline constexpr unsigned BubbleTierCapacity=32;
inline constexpr std::size_t BubbleTierBytes=CompactBottleBytes+
    (2*BubbleTierCapacity+(BubbleTierCapacity+7)/8)*sizeof(V4);
static_assert(BubbleTierBytes==3760);

inline bool BubbleTierEligible(int count){
    return count>0&&static_cast<unsigned>(count)<=BubbleTierCapacity;
}

inline void PackBubbleTier(const Constants& constants,void* destination){
    const auto* source=reinterpret_cast<const std::byte*>(&constants);
    auto* output=static_cast<std::byte*>(destination);
    const auto copy=[&](std::size_t begin,std::size_t size){
        std::memcpy(output,source+begin,size);
        output+=size;
    };
    copy(0,offsetof(Constants,bubbles)+BubbleTierCapacity*sizeof(V4));
    copy(offsetof(Constants,bubbleCount),offsetof(Constants,bubbleGroups)-offsetof(Constants,bubbleCount)+
        ((BubbleTierCapacity+7)/8)*sizeof(V4));
    copy(offsetof(Constants,wetFilm),offsetof(Constants,bubbleShape)-offsetof(Constants,wetFilm)+BubbleTierCapacity*sizeof(V4));
    copy(offsetof(Constants,liquidGradient),sizeof(Constants)-offsetof(Constants,liquidGradient));
}
}
