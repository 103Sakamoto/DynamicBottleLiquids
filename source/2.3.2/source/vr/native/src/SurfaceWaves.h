#pragma once
#include "Simulation.h"
#include <cmath>

namespace nuka {
inline constexpr float WaveTurn=6.283185307179586f;

SurfaceSection MeasureSurfaceSection(const Settings& settings,Vec normal);
void EnsureSurfaceSection(const Settings& settings,Motion& motion,Vec bottleUp);
void SeedSurfaceWaves(SurfaceWaveMotion& waves,std::uint32_t seed);
void UpdateSurfaceWaves(const Settings& settings,Motion& motion,Constants& constants,
    Vec bottleUp,float excitation,float dt,float motionWeight);

inline float SurfaceWaveHeightBound(const Constants& c) {
    return c.wave.x+c.waveDetail.x+c.wave.y;
}

inline float SurfaceWaveHeight(const Constants& c,Vec position) {
    if(SurfaceWaveHeightBound(c)==0)return 0;
    const auto mode=[&](const V4& k) {
        return std::sin(Dot(position,{k.x,k.y,k.z})+k.w);
    };
    return c.wave.x*mode(c.waveModes[0])+c.waveDetail.x*mode(c.waveModes[1])+
        c.wave.y*mode(c.waveModes[2]);
}

inline WaveBasis WaveWeights(const Constants& c) {
    const auto p0=c.waveModes[0].w,p1=c.waveModes[1].w,p2=c.waveModes[2].w;
    return {c.wave.x*std::cos(p0),c.wave.x*std::sin(p0),
            c.waveDetail.x*std::cos(p1),c.waveDetail.x*std::sin(p1),
            c.wave.y*std::cos(p2),c.wave.y*std::sin(p2)};
}

inline float SurfaceWaveHeight(const WaveBasis& basis,const WaveBasis& weights) {
    return (basis.s0*weights.s0+basis.c0*weights.c0)+
           (basis.s1*weights.s1+basis.c1*weights.c1)+
           (basis.s2*weights.s2+basis.c2*weights.c2);
}

inline V4 BlendWaveMode(V4 a,V4 b,float fraction) {
    return {std::lerp(a.x,b.x,fraction),std::lerp(a.y,b.y,fraction),std::lerp(a.z,b.z,fraction),
        a.w+std::remainder(b.w-a.w,WaveTurn)*fraction};
}
}
