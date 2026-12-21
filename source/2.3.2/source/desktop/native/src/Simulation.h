#pragma once
#include "ShotBubbleConfig.h"
#include "SceneBubbleBudget.h"
#include "SimulationTimings.h"
#include <array>
#include <vector>
#include <random>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace nuka {
struct Vec { float x{},y{},z{}; Vec operator+(Vec b)const{return{x+b.x,y+b.y,z+b.z};} Vec operator-(Vec b)const{return{x-b.x,y-b.y,z-b.z};} Vec operator*(float a)const{return{x*a,y*a,z*a};} };
float Dot(Vec a,Vec b);
float Length(Vec a);
Vec Normalize(Vec a);
struct alignas(16) V4 { float x{},y{},z{},w{}; };
// Shared prefix with Bottle.hlsl; FO4Bottle.hlsl additionally consumes meshToWorld.
struct alignas(16) Constants {
    float matrix[16]{};
    V4 eye{},plane{},rings[16]{};
    V4 wave{},optics{},trace{},absorption{},scatter{},emission{},glassAbsorption{},foamColor{}; // wave: primary and broad amplitudes, ripple clock, trace steps
    V4 bubbles[256]{};
    int bubbleCount{}; float padding[3]{};
    int ringCount{};float capZ{},foam{};int debug{};
    // Native reflection basis, independent of the canonical liquid coordinate system.
    V4 meshToWorld[3]{{1,0,0,0},{0,1,0,0},{0,0,1,0}};
    V4 surfaceDirection[4]{},surfaceLight[4]{};
    float sunMatrices[4][16]{};
    V4 sunBounds[4]{},sunInfo{},sunSlices{},sunVolume{},worldOrigin{},materialFlags{};
    V4 bubbleGroups[32]{}; // conservative bounds for eight nearby spheres
    V4 wetFilm[64]{}; // 16 height rows x 16 angular samples, packed four per vector
    V4 wetInfo{}; // exposed strength, bottom, height-to-row scale, reserved
    V4 wetTuning{0,.15f,.8f,3.5f};
    V4 waveDetail{}; // fine amplitude, slope bound, roughness slope, surface-noise envelope
    // Authored Effect cubemap strength, lighting influence, LIGHTING variant, appearance reflection multiplier.
    // Independent of the liquid/detail distance weights.
    V4 surfaceEnvironment{1,1,0,0};
    V4 simulationToMesh[3]{{1,0,0,0},{0,1,0,0},{0,0,1,0}};
    // Original BGSM response for converted glass. Effect materials stay live.
    V4 surfaceSpecular{1,1,1,1}; // colour, multiplier
    V4 surfaceResponse{1,5,0,1}; // smoothness, Fresnel power, BGSM family, original env scale
    V4 surfaceAlpha{1,0,0,0}; // live base alpha, FALLOFF, reserved, reserved
    V4 surfaceFalloff{0,1,1,1}; // live native falloff constants (already in cosine space)
    // Appended only: all native surface/transform constant offsets stay unchanged.
    V4 bubbleShape[256]{}; // local unit axis + volume-preserving axial stretch; zero = sphere
    V4 liquidGradient[16]{}; // linear RGB, bottom-to-surface; optional material rule
    V4 gradientInfo{}; // count, projected cavity bottom, inverse liquid depth, reserved
    int shakingCount{},surfaceCount{},carbonationCount{},countPadding{}; // CPU submission metadata
    // User-approved saved preset, 2026-11-10; no runtime tuning override.
    V4 dropletSize{.385f,1.f,5.f,1.f};
    V4 dropletShape{.75f,3.f,1.f,.28f};
    V4 dropletLighting{2.f,.3f,1.f,1.5f};
    V4 waveModes[3]{}; // XYZ spatial vectors, W phase in radians
};
static_assert(sizeof(Constants)==11376);
static_assert(offsetof(Constants,waveModes)==11328);
static_assert(offsetof(Constants,dropletSize)==11280);
static_assert(offsetof(Constants,bubbleShape)==6896);
inline void CopyLiveConstants(Constants& dst,const Constants& src){
    std::memcpy(&dst,&src,offsetof(Constants,bubbles));
    std::memcpy(&dst.bubbleCount,&src.bubbleCount,offsetof(Constants,bubbleGroups)-offsetof(Constants,bubbleCount));
    std::memcpy(&dst.wetInfo,&src.wetInfo,offsetof(Constants,bubbleShape)-offsetof(Constants,wetInfo));
    std::memcpy(&dst.liquidGradient,&src.liquidGradient,sizeof(Constants)-offsetof(Constants,liquidGradient));
    if(src.wetInfo.x>0)std::memcpy(dst.wetFilm,src.wetFilm,sizeof(dst.wetFilm));
    const int count=src.bubbleCount>0?(src.bubbleCount<256?src.bubbleCount:256):0;
    if(count>0){
        std::memcpy(dst.bubbles,src.bubbles,std::size_t(count)*sizeof(V4));
        std::memcpy(dst.bubbleShape,src.bubbleShape,std::size_t(count)*sizeof(V4));
        const int groups=(count+7)>>3;
        std::memcpy(dst.bubbleGroups,src.bubbleGroups,std::size_t(groups)*sizeof(V4));
    }
}
struct SimulationOverrides {
    float fill{};
    bool hasFill=false;
    bool shotBubbles=false;
    ShotBubbleConfig shotConfig{};
    float radiusMin{},radiusMax{};
};
struct SampleSlice {
    float zMin{},zMax{},rMax{},meniscusMin{},meniscusMax{};
    double weightSum{};
};
struct Settings {
    Constants base{};
    float fill{},frequency{},damping{},gain{},maxTilt{},foamStrength{};
    ShotBubbleConfig shotConfig;
    bool shotBubbles=false; // Isolated Acid Soaker emission; no resting carbonation.
    float intensity{},baseline{},movement{},radiusMin{},radiusMax{},rise{},settle{};
    std::vector<V4> samples;
    std::vector<float> sampleMeniscus;
    std::vector<SampleSlice> sampleSlices;
    double sampleTotalVolume=0;
    size_t sampleSliceStride=0;
    size_t sampleSliceCount=0;
    std::vector<V4> wetSamples;
    std::array<V4,16> wetRings{};int wetRingCount=0;
    float shakingBubbles{}; // 0..1, independent of resting carbonation
    float wetMaxCoordinate=0;
};
struct SurfaceSection {
    Vec center{},along{1,0,0},across{0,1,0};
    float alongRadius{},acrossRadius{},area{},depth{};
};
struct WaveBasis { float s0{},c0{},s1{},c1{},s2{},c2{}; };
struct SurfaceWaveMotion {
    SurfaceSection section;
    Vec up{},tangent{1,0,0};
    std::array<V4,16> rings{};
    int ringCount=0;
    float fill=-1, age=0, refreshInterval=.1f, maxWallPhase=0;
    float sloshRate=1.f,sloshDecay=1.f;
    std::array<float,3> energy{},phase{0,0,1.1f},rate{1,1,1},decay{1,1,1};
    std::array<Vec,3> vectors{};
    std::vector<WaveBasis> volumeBasis,wallBasis;
};
struct Particle {Vec position;float radius,speed,age;float baseRadius{};Vec velocity{},shapeAxis{0,0,1};float stretch=1,stretchVelocity{};};
inline float ShakingLifetime(float phase){return 8.f+4.f*phase/6.2831853f;}
struct ShakingParticle {Vec position,velocity;float radius{},baseRadius{},age{},phase{};Vec shapeAxis{0,0,1};float stretch=1,stretchVelocity{};};
struct SurfaceBubble {Vec position;float radius{},age{},visibleRadius{};};
struct Motion {
    BubbleLimits bubbleLimits;
    unsigned pendingShots=0;
    double last{};
    float time{},activity{},credit{},foamActivity{},fineRippleDrive{},surfaceNoise{};
    float restWorldThreshold=0.f,worldScale=1.f,quietSurfaceAge=0.f;
    SurfaceWaveMotion surface;
    Vec lastPosition{},lastUp{0,0,1},velocity{},slosh{},sloshVelocity{};
    std::array<float,256> wetFilm{};
    std::vector<Particle> bubbles;
    std::vector<SurfaceBubble> surfaceBubbles;
    std::array<Vec,4> bubbleSources{};
    std::array<bool,4> bubbleSourceValid{};
    Vec solvedNormal{};
    float solvedHeight{},solvedFill{},solvedAmplitude=-1;
    std::mt19937 random{12345};
    float shakeActivity{},shakeCredit{},shakeAngularSpeed{};
    std::vector<ShakingParticle> shaking;
    std::mt19937 shakeRandom{54321}; // Never advances the carbonation RNG.
    Vec shakeOmega{},previousShakeAcceleration{},previousShakeOmega{};
    float previousShakeDrive{},shakeBurstCooldown{};
    Vec emissionOmega{},previousEmissionOmega{};
    bool emissionValid=true;
    float rotationMemory{},filteredAngularAcceleration{},flowEnergy{};
    // Emission-only measurements. Physical slosh and render transforms retain
    // the original world acceleration/basis. Translation is carry-relative.
    float emissionVerticalSpeed{},emissionVerticalAcceleration{};
    bool emissionTranslationValid=false;
    float rotationStroke{},verticalStroke{},verticalStrokeSpeed{},previousVerticalSpeed{};
    float bubbleSizeSpeed{},emissionSpeedHold{},bubbleSizeHold{};
    float verticalPeakAge{},triggerSizeSpeed{};
    unsigned triggerSources{},shakingBirths{};
    unsigned carbTransfer{},carbExpiry{},carbTiny{},carbInvalid{},carbBudget{},carbCleared{},carbContain{};
    unsigned foamRetained{},foamFitRejected{},shakeTimedOut{},shakeWallBlocked{},shakeTransferred{},shakeSurfacePopped{};
};
inline void ApplyBubbleLimits(Motion& m,BubbleLimits limits){
    m.bubbleLimits=limits;
    if(m.shaking.size()>limits.shaking)m.shaking.resize(limits.shaking);
    if(m.surfaceBubbles.size()>limits.foam)m.surfaceBubbles.resize(limits.foam);
    if(m.bubbles.size()>limits.carbonation)m.bubbles.resize(limits.carbonation);
}
inline bool WithinEffectDistance(Vec bottle,Vec camera){auto d=bottle-camera;return Dot(d,d)<=768.f*768.f;}
inline bool WithinDetailDistance(Vec bottle,Vec camera){auto d=bottle-camera;return Dot(d,d)<=256.f*256.f;}
inline void ApplyDetailDistance(Constants& c,bool detail){c.optics.w=detail?0.f:1.f;if(!detail){c.trace.z=0;c.bubbleCount=0;c.scatter.w=0;c.wetInfo={};}}
void MakeSamples(Settings& s);
float CavityRadius(const Constants& c,float z);
float MeniscusHeight(const Constants& c,Vec p);
void SimulateInto(Constants& c,const Settings& s,Motion& m,Vec localAcceleration,Vec up,float dt,bool detail=true,bool held=false,float motionWeight=1.f,SimulationTimings* timings=nullptr,const SimulationOverrides* overrides=nullptr);
Constants Simulate(const Settings& s,Motion& m,Vec localAcceleration,Vec up,float dt,bool detail=true,bool held=false,float motionWeight=1.f,SimulationTimings* timings=nullptr);
}

