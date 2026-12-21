#pragma once
#include "Simulation.h"

namespace nuka {
inline bool ZeroWaveEligible(const Constants& k) {
    return k.padding[1]>=1 && k.optics.w<2 && k.trace.z==0 &&
        k.wave.x==0 && k.wave.y==0 && k.waveDetail.x==0;
}
}
