#include "Simulation.h"
#include "SurfaceWaves.h"
#include "BubbleFlow.h"
#include "BubbleTrigger.h"
#include <DirectXMath.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
namespace nuka {
float Dot(Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
float Length(Vec a){return std::sqrt(Dot(a,a));}
Vec Normalize(Vec a){return a*(1/std::max(Length(a),0.00001f));}
inline float Hypot2(float x,float y){return std::sqrt(x*x+y*y);}
namespace {
struct FastWaveEval {
    bool active=false;
    DirectX::XMVECTOR kx{},ky{},kz{},kw{},amps{};
    explicit FastWaveEval(const Constants& c):active(SurfaceWaveHeightBound(c)>0){
        if(active){
            kx=DirectX::XMVectorSet(c.waveModes[0].x,c.waveModes[1].x,c.waveModes[2].x,0.f);
            ky=DirectX::XMVectorSet(c.waveModes[0].y,c.waveModes[1].y,c.waveModes[2].y,0.f);
            kz=DirectX::XMVectorSet(c.waveModes[0].z,c.waveModes[1].z,c.waveModes[2].z,0.f);
            kw=DirectX::XMVectorSet(c.waveModes[0].w,c.waveModes[1].w,c.waveModes[2].w,0.f);
            amps=DirectX::XMVectorSet(c.wave.x,c.waveDetail.x,c.wave.y,0.f);
        }
    }
    inline float operator()(Vec q) const {
        if(!active)return 0.f;
        using namespace DirectX;
        const XMVECTOR phase=XMVectorMultiplyAdd(kz,XMVectorReplicate(q.z),
            XMVectorMultiplyAdd(ky,XMVectorReplicate(q.y),
                XMVectorMultiplyAdd(kx,XMVectorReplicate(q.x),kw)));
        const XMVECTOR s=XMVectorSin(phase);
        return XMVectorGetX(XMVector3Dot(s,amps));
    }
};
inline float MinCavityRadius3(const Constants& c,float z,float extent){
    const int count=c.ringCount;
    if(count<2)return 0.f;
    const float z0=z-extent,z2=z+extent;
    if(z0<c.rings[0].x||z2>c.rings[count-1].x)return 0.f;
    int i=1;
    auto eval=[&](float qz){
        while(i<count&&qz>c.rings[i].x)++i;
        if(i>=count)return 0.f;
        const auto a=c.rings[i-1],b=c.rings[i];
        return a.y+(b.y-a.y)*((qz-a.x)/(b.x-a.x));
    };
    const float r0=eval(z0);
    const float r1=eval(z);
    const float r2=eval(z2);
    return std::min(r0,std::min(r1,r2));
}
}
float CavityRadius(const Constants& c,float z){
    for(int i=1;i<c.ringCount;i++)if(z>=c.rings[i-1].x&&z<=c.rings[i].x){auto a=c.rings[i-1],b=c.rings[i];return std::lerp(a.y,b.y,(z-a.x)/(b.x-a.x));}return 0;
}
void MakeSamples(Settings& s){
    s.wetSamples.clear();
    s.wetSamples.reserve(256);
    s.wetRingCount=s.base.ringCount;
    std::copy_n(s.base.rings,16,s.wetRings.begin());
    s.wetMaxCoordinate=0;
    float bottom=s.base.rings[0].x,span=std::max(s.base.rings[s.base.ringCount-1].x-bottom,.001f);
    for(int row=0;row<16;row++){
        float z=bottom+span*row/15,rad=CavityRadius(s.base,z)*.98f;
        for(int k=0;k<16;k++){
            float a=k*6.283185307f/16;Vec q{std::cos(a)*rad,std::sin(a)*rad,z};
            s.wetSamples.push_back({q.x,q.y,q.z,MeniscusHeight(s.base,q)});
            s.wetMaxCoordinate=std::max(s.wetMaxCoordinate,std::abs(q.x)+std::abs(q.y)+std::abs(q.z)+std::abs(s.wetSamples.back().w));
        }
    }
    s.samples.clear();s.samples.reserve(64*80);
    s.sampleMeniscus.clear();s.sampleMeniscus.reserve(64*80);
    s.sampleSlices.clear();s.sampleSlices.reserve(64);
    s.sampleTotalVolume=0;
    const auto& c=s.base;float dz=(c.rings[c.ringCount-1].x-c.rings[0].x)/64;
    for(int k=0;k<64;k++){
        SampleSlice slice{1e30f,-1e30f,0.f,1e30f,-1e30f,0.0};
        for(int j=0;j<5;j++)for(int i=0;i<16;i++){
            // Stratify heights within each slice so an upright plane does not jump by an entire slice's volume.
            float z=c.rings[0].x+(k+(((j*16+i)*37%80)+.5f)/80)*dz;
            float R=CavityRadius(c,z),w=3.14159265f*R*R*dz/80;
            float r=R*std::sqrt((j+.5f)/5),a=6.2831853f*(i+.5f+(k%2)*.25f)/16;
            const float px=r*std::cos(a),py=r*std::sin(a);
            s.samples.push_back({px,py,z,w});
            const float men=MeniscusHeight(s.base,{px,py,z});
            s.sampleMeniscus.push_back(men);
            if(z<slice.zMin)slice.zMin=z;
            if(z>slice.zMax)slice.zMax=z;
            const float rad=Hypot2(px,py);
            if(rad>slice.rMax)slice.rMax=rad;
            if(men<slice.meniscusMin)slice.meniscusMin=men;
            if(men>slice.meniscusMax)slice.meniscusMax=men;
            slice.weightSum+=w;
        }
        s.sampleTotalVolume+=slice.weightSum;
        s.sampleSlices.push_back(slice);
    }
    s.sampleSliceStride=80;
    s.sampleSliceCount=s.samples.size();
}
float MeniscusHeight(const Constants& c,Vec p){
    float bottom=c.rings[0].x,top=c.rings[c.ringCount-1].x;
    float wall=std::min(CavityRadius(c,std::clamp(p.z,bottom,top))-std::hypot(p.x,p.y),std::min(p.z-bottom,top-p.z));
    // Match LiquidCore.inc; cached samples retain volume conservation.
    float t=std::clamp(1.f-wall/.35f,0.f,1.f);
    return .06f*t*t*t;
}
// Retain existing particles; no new shader resources or unbounded emission.
static bool RetainSurfaceBubble(const Settings& s,Motion& m,Vec position,float radius){
    if(s.foamStrength<=0||s.intensity<=0||s.fill<=0||s.fill>=1||radius<=.001f||m.surfaceBubbles.size()>=m.bubbleLimits.foam)return false;
    m.surfaceBubbles.push_back({position,radius,0,radius});++m.foamRetained;return true;
}
static void ShakingBubbles(const Settings& s,Motion& m,Constants& c,Vec acceleration,Vec up,float dt,bool detail){
    m.shakingBirths=0;
    if(!detail||s.shakingBubbles<=0||s.fill<=0||s.fill>=1||s.samples.empty()){
        m.shaking.clear();m.shakeActivity=m.shakeCredit=m.previousShakeDrive=m.shakeBurstCooldown=0;
        ClearBubbleTrigger(m);m.flowEnergy=0;return;
    }
    if(dt<=0)return;
    const float span=c.rings[c.ringCount-1].x-c.rings[0].x;
    auto trigger=UpdateBubbleTrigger(m,span,dt);float drive=trigger.drive;
    m.shakeActivity+=(drive-m.shakeActivity)*(1-std::exp(-dt/(drive>m.shakeActivity?.015f:.09f)));
    m.flowEnergy=std::max(m.shakeActivity,m.flowEnergy*std::exp(-dt/.45f));
    m.shakeBurstCooldown=std::max(0.f,m.shakeBurstCooldown-dt);
    bool burst=drive>.55f&&m.shakeBurstCooldown==0&&(m.previousShakeDrive<.3f||trigger.reversal);
    // A gentle qualified vertical stroke may last only a few updates. Give its
    // onset one tiny-particle credit rather than requiring a post-motion tail
    // to accumulate enough credit. Strong strokes keep the existing burst.
    bool verticalOnset=drive>0&&m.previousShakeDrive==0&&(m.triggerSources&2);
    m.previousShakeDrive=drive;m.previousShakeOmega=m.emissionOmega;
    if(m.shaking.empty()&&m.shakeActivity<.001f){m.shakeActivity=m.shakeCredit=0;return;}
    const Vec normal{c.plane.x,c.plane.y,c.plane.z};
    const BubbleFlow flow(c,m,up,acceleration);
    const FastWaveEval waveAt(c);
    auto clearance=[&](Vec q){return c.plane.w-Dot(q,normal)+waveAt(q);};
    auto walls=[&](Vec q,float radius){
        if(q.z-radius<c.rings[0].x||q.z+radius>c.rings[c.ringCount-1].x)return false;
        float inner=MinCavityRadius3(c,q.z,radius);
        return Hypot2(q.x,q.y)+radius<inner;
    };
    auto contain=[&](ShakingParticle& p){
        float r=p.baseRadius*BubbleStretchLimit(p.baseRadius);
        float bottom=c.rings[0].x+r+.001f,top=c.rings[c.ringCount-1].x-r-.001f;
        if(bottom>=top)return false;
        if(p.position.z<bottom){p.position.z=bottom;p.velocity.z=std::max(0.f,p.velocity.z);}
        if(p.position.z>top){p.position.z=top;p.velocity.z=std::min(0.f,p.velocity.z);}
        float inner=MinCavityRadius3(c,p.position.z,r)-r-.001f;
        if(inner<=.001f)return false;
        float radial=Hypot2(p.position.x,p.position.y);
        if(radial>inner){
            Vec n{p.position.x/radial,p.position.y/radial,0};
            p.position.x=n.x*inner;p.position.y=n.y*inner;
            p.velocity=p.velocity-n*std::max(0.f,Dot(p.velocity,n));
        }
        return true;
    };
    int steps=std::max(1,int(std::ceil(dt*120)));float h=dt/steps;
    for(auto& p:m.shaking){
        const float lifetime=ShakingLifetime(p.phase);
        float size=std::clamp(p.baseRadius/.3f,0.f,1.f);
        float response=1-std::exp(-h/(.012f+.035f*size));
        for(int step=0;step<steps;step++){
        p.age+=h;
        p.velocity=p.velocity+(flow.Target(p.position,span*(.30f+.70f*size))-p.velocity)*response;
        const Vec previousPosition=p.position;
        p.position=p.position+p.velocity*h;
        if(!contain(p)){
            // Previous valid location is a bounded, cheap collision fallback.
            p.position=previousPosition;p.velocity={};++m.shakeWallBlocked;
        }
        float gap=clearance(p.position);
            if(gap<=.65f*p.radius && RetainSurfaceBubble(s,m,p.position,p.radius)){
                ++m.shakeTransferred;p.radius=0;break;
            }
        if(gap<=.002f){++m.shakeSurfacePopped;p.radius=0;break;}
        float birth=std::clamp(p.age/.05f,0.f,1.f);birth=birth*birth*(3-2*birth);
        // Keep full size until contact when foam can accept the bubble.
        const bool foamAvailable=s.foamStrength>0&&s.intensity>0&&m.surfaceBubbles.size()<m.bubbleLimits.foam;
        float pop=foamAvailable?1.f:std::clamp(gap/std::max(p.baseRadius,.001f),0.f,1.f);
        p.radius=p.baseRadius*(.25f+.75f*birth)*pop*std::clamp((lifetime-p.age)/1.f,0.f,1.f);
        }
        if(p.age<lifetime&&p.radius>.001f)DeformBubble(p,flow,p.phase,m.time,dt);
    }
    std::erase_if(m.shaking,[&](const auto& p){if(p.age>=ShakingLifetime(p.phase)){++m.shakeTimedOut;return true;}return p.radius<.001f;});
    const float excitation=std::clamp(std::min(m.shakeActivity,drive),0.f,1.f);
    const int cap=std::min(int(m.bubbleLimits.shaking),8+int(std::ceil(56*excitation)));
    if(excitation>.025f&&m.emissionValid){
        if(burst){m.shakeCredit+=s.shakingBubbles*(3+9*excitation);m.shakeBurstCooldown=.06f;}
        else if(verticalOnset)m.shakeCredit+=s.shakingBubbles;
        m.shakeCredit=std::min(m.shakeCredit+dt*s.shakingBubbles*(12+200*excitation),24.f);
        int births=std::max(0,std::min(cap-int(m.shaking.size()),int(m.shakeCredit)));
        m.shakeCredit-=std::floor(m.shakeCredit);
        std::uniform_real_distribution<float> random(0,1);
        float maximum=std::min(.3f,c.rings[0].z*.12f);
        for(int i=0;i<births;i++){
            float category=random(m.shakeRandom),variation=random(m.shakeRandom);
            float radius=maximum*ShakingRadiusFraction(trigger.sizeSpeed,category,variation);
            float bound=radius*BubbleStretchLimit(radius);
            for(int attempt=0;attempt<24;attempt++){
            auto sample=s.samples[std::min(s.samples.size()-1,size_t(random(m.shakeRandom)*s.samples.size()))];
            Vec q{sample.x,sample.y,sample.z};
            float margin=bound*(1+c.waveDetail.y);
            float depth=clearance(q);
            if(!walls(q,bound)||depth<margin||depth>span*.28f+bound)continue;
            bool overlaps=false;for(const auto& p:m.shaking)if(Length(q-p.position)<(radius+p.baseRadius)*.75f){overlaps=true;break;}
            if(overlaps)continue;
            Vec velocity=flow.Target(q,span*.5f)-normal*(span*.8f);
            m.shaking.push_back({q,ShakeLimit(velocity,span*3),radius*.25f,radius,0,random(m.shakeRandom)*6.2831853f});++m.shakingBirths;break;
            }
        }
    }else m.shakeCredit=0;
}
Constants Simulate(const Settings& s,Motion& m,Vec acceleration,Vec up,float dt,bool detail,bool held,float motionWeight,SimulationTimings* timings){
    Constants c{};
    SimulateInto(c,s,m,acceleration,up,dt,detail,held,motionWeight,timings,nullptr);
    return c;
}
void SimulateInto(Constants& c,const Settings& s,Motion& m,Vec acceleration,Vec up,float dt,bool detail,bool held,float motionWeight,SimulationTimings* timings,const SimulationOverrides* overrides){
    SimulationStageTimer timer(timings);
    ApplyBubbleLimits(m,m.bubbleLimits);
    CopyLiveConstants(c,s.base);
    const float fill=overrides&&overrides->hasFill?overrides->fill:s.fill;
    const bool shotBubbles=overrides&&overrides->shotBubbles?true:s.shotBubbles;
    const ShotBubbleConfig& shotConfig=overrides&&overrides->shotBubbles?overrides->shotConfig:s.shotConfig;
    const float radiusMin=overrides&&overrides->shotBubbles?overrides->radiusMin:s.radiusMin;
    const float radiusMax=overrides&&overrides->shotBubbles?overrides->radiusMax:s.radiusMax;
    up=Normalize(up);dt=std::clamp(dt,0.f,.05f);float shakeDrive=0;
    float sloshFrequency=6.2831853f*.894051f*3.f;
    if(dt>0){
        // Reject extreme single-update impulses, then integrate in seconds.
        float accelerationLength=Length(acceleration);
        if(accelerationLength>6000)acceleration=acceleration*(6000/accelerationLength);
        // Acceleration is transformed from world space by the adapter, never a rotated world position.
        float angular=Length(up-m.lastUp)/dt;
        float target=std::clamp(angular/2+Length(acceleration)/1500,0.f,1.f);
        shakeDrive=target;
        m.activity=target+(m.activity-target)*std::exp(-dt/(target>m.activity?.08f:s.settle));
        EnsureSurfaceSection(s,m,up);
        Vec lateral=acceleration-up*Dot(acceleration,up);
        m.sloshVelocity=m.sloshVelocity+(m.lastUp-up)*(s.gain*4)+lateral*(-s.gain*.006f*dt);
        int steps=std::max(1,int(std::ceil(dt*240)));float step=dt/steps;
        const float decay=2.302585093f/std::max(10.f*m.surface.sloshDecay,.1f);
        const float wd=6.2831853f*.894051f*std::sqrt(1.f-.11f*.11f)*3.f*m.surface.sloshRate;
        const float w=std::sqrt(wd*wd+decay*decay);
        sloshFrequency=w;
        for(int i=0;i<steps;i++){
            m.sloshVelocity=m.sloshVelocity+(m.slosh*(-w*w)+m.sloshVelocity*(-2.f*decay))*step;
            m.slosh=m.slosh+m.sloshVelocity*step;
            float length=Length(m.slosh);
            if(length>s.maxTilt){m.slosh=m.slosh*(s.maxTilt/length);m.sloshVelocity=m.sloshVelocity*.3f;}
        }
        // Fully settled instances can reuse their cached volume solution.
        if(Length(m.slosh)<.00001f&&Length(m.sloshVelocity)<.00001f){m.slosh={};m.sloshVelocity={};}
        m.time+=dt;
    }
    m.lastUp=up;
    motionWeight=std::clamp(motionWeight,0.f,1.f);
    Vec normal=Normalize(up+m.slosh*motionWeight);
    UpdateSurfaceWaves(s,m,c,up,shakeDrive,dt,motionWeight);
    if(m.restWorldThreshold>0.f&&dt>0.f){
        const float sectionRadius=std::hypot(m.surface.section.alongRadius,m.surface.section.acrossRadius);
        const float sloshEnvelope=std::sqrt(
            Dot(m.slosh,m.slosh)+
            Dot(m.sloshVelocity,m.sloshVelocity)/std::max(sloshFrequency*sloshFrequency,.0001f));
        const float waveEnvelope=SurfaceWaveHeightBound(c);
        const float surfaceDisplacement=2.f*(waveEnvelope+sectionRadius*sloshEnvelope)*std::abs(m.worldScale);
        if(shakeDrive>=.01f||surfaceDisplacement>=m.restWorldThreshold){
            m.quietSurfaceAge=0.f;
        }else{
            const float before=m.quietSurfaceAge;
            m.quietSurfaceAge=std::min(before+dt,.6f);
            auto weight=[](float age){
                const float t=std::clamp((age-.2f)/.4f,0.f,1.f);
                return 1.f-t*t*(3.f-2.f*t);
            };
            const float oldWeight=weight(before),newWeight=weight(m.quietSurfaceAge);
            const float factor=oldWeight>0.f?newWeight/oldWeight:0.f;
            for(float& e:m.surface.energy){e*=factor;if(e<.0001f)e=0.f;}
            m.fineRippleDrive*=factor;if(m.fineRippleDrive<.0001f)m.fineRippleDrive=0.f;
            m.slosh=m.slosh*factor;m.sloshVelocity=m.sloshVelocity*factor;
            if(Length(m.slosh)<.00001f&&Length(m.sloshVelocity)<.00001f){m.slosh={};m.sloshVelocity={};}
            c.wave.x*=factor;c.wave.y*=factor;
            c.waveDetail.x*=factor;c.waveDetail.y*=factor;c.waveDetail.z*=factor;
            if(SurfaceWaveHeightBound(c)<1e-6f){
                c.wave.x=c.wave.y=c.waveDetail.x=c.waveDetail.y=c.waveDetail.z=0.f;
            }
            normal=Normalize(up+m.slosh*motionWeight);
        }
    }
    const float amplitude=SurfaceWaveHeightBound(c);
    const bool animated=amplitude>0;
    const auto waveWeights=animated?WaveWeights(c):WaveBasis{};
    // Keep the reflection envelope continuous through motion and settling.
    const float rippleScaleRadius=std::max(c.rings[0].z,.001f);
    float noiseTarget=detail&&animated?std::clamp(amplitude/(rippleScaleRadius*.15f),0.f,1.f):0.f;
    if(dt>0){
        float response=noiseTarget>m.surfaceNoise?.12f:.06f;
        m.surfaceNoise+=(noiseTarget-m.surfaceNoise)*(1-std::exp(-dt/response));
        if(noiseTarget==0&&m.surfaceNoise<.0001f)m.surfaceNoise=0;
    }
    timer.End(0);
    float height=m.solvedHeight;
    bool reuse=amplitude==0&&m.solvedAmplitude==0&&fill==m.solvedFill&&
        normal.x==m.solvedNormal.x&&normal.y==m.solvedNormal.y&&normal.z==m.solvedNormal.z;
    const FastWaveEval waveAt(c);
    if(!reuse){
        const size_t sampleCount=s.samples.size();
        const bool cachedWave=m.surface.volumeBasis.size()==sampleCount;
        const bool cachedMeniscus=s.sampleMeniscus.size()==sampleCount;
        const V4* samplesPtr=s.samples.data();
        const float* meniscusPtr=cachedMeniscus?s.sampleMeniscus.data():nullptr;
        const WaveBasis* wavePtr=cachedWave?m.surface.volumeBasis.data():nullptr;
        const float nx=normal.x,ny=normal.y,nz=normal.z;
        const size_t sliceCount=s.sampleSlices.size();
        const bool hasSlices=sampleCount>0&&sliceCount>0&&sliceCount<=64&&
            s.sampleSliceCount==sampleCount&&s.sampleSliceStride>0&&
            cachedMeniscus&&(!animated||cachedWave);
        bool solvedFast=false;
        if(hasSlices){
            const SampleSlice* slicesPtr=s.sampleSlices.data();
            const float radial=Hypot2(nx,ny);
            constexpr float kSlack=1e-3f;
            float sLo[64],sHi[64];
            float globalLow=1e30f,globalHigh=-1e30f;
            for(size_t k=0;k<sliceCount;++k){
                const auto& sl=slicesPtr[k];
                const float za=sl.zMin*nz,zb=sl.zMax*nz;
                const float zLo=za<zb?za:zb,zHi=za<zb?zb:za;
                const float rad=radial*sl.rMax;
                const float lo=zLo-rad-amplitude-sl.meniscusMax-kSlack;
                const float hi=zHi+rad+amplitude-sl.meniscusMin+kSlack;
                sLo[k]=lo;sHi[k]=hi;
                if(lo<globalLow)globalLow=lo;
                if(hi>globalHigh)globalHigh=hi;
            }
            if(fill<=0){
                height=globalLow-100.f;
                solvedFast=true;
            }else if(fill>=1){
                height=globalHigh+100.f;
                solvedFast=true;
            }else if(s.sampleTotalVolume>0&&globalHigh>globalLow){
                const double target=s.sampleTotalVolume*fill;
                // Narrow [hLo, hHi] with exact slice bounds:
                // volume(hLo) <= possible(hLo) < target <= definite(hHi) <= volume(hHi).
                float lo1=globalLow,hi1=globalHigh;
                for(int step=0;step<10;++step){
                    const float mid=(lo1+hi1)*.5f;
                    double possible=0;
                    for(size_t k=0;k<sliceCount;++k)if(sLo[k]<=mid)possible+=slicesPtr[k].weightSum;
                    if(possible<target)lo1=mid;else hi1=mid;
                }
                const float hLo=lo1;
                float lo2=hLo,hi2=globalHigh;
                for(int step=0;step<10;++step){
                    const float mid=(lo2+hi2)*.5f;
                    double definite=0;
                    for(size_t k=0;k<sliceCount;++k)if(sHi[k]<=mid)definite+=slicesPtr[k].weightSum;
                    if(definite>=target)hi2=mid;else lo2=mid;
                }
                const float hHi=hi2;
                size_t activeSliceCount=0;
                for(size_t k=0;k<sliceCount;++k){
                    if(sHi[k]>hLo&&sLo[k]<=hHi)++activeSliceCount;
                }
                // Only use slice-filtered gather when slice culling actually skips a meaningful
                // fraction of the bottle; near-horizontal bottles fall through to the branchless scan.
                if(activeSliceCount<=sliceCount*9/16){
                    thread_local std::vector<std::pair<float,float>> activeSamples;
                    const size_t stride=s.sampleSliceStride;
                    const size_t maxActive=std::min(sampleCount,activeSliceCount*stride);
                    if(activeSamples.size()<maxActive)activeSamples.resize(maxActive);
                    auto* writePtr=activeSamples.data();
                    size_t activeCount=0;
                    double fixedBelow=0,activeVolume=0;
                    for(size_t k=0;k<sliceCount;++k){
                        if(sHi[k]<=hLo){fixedBelow+=slicesPtr[k].weightSum;continue;}
                        if(sLo[k]>hHi)continue;
                        const size_t begin=k*stride;
                        const size_t end=std::min(begin+stride,sampleCount);
                        if(!animated){
                            for(size_t index=begin;index<end;++index){
                                const auto& p=samplesPtr[index];
                                const float d=p.x*nx+p.y*ny+p.z*nz-meniscusPtr[index];
                                if(d<=hLo)fixedBelow+=p.w;
                                else if(d<=hHi){writePtr[activeCount++]={d,p.w};activeVolume+=p.w;}
                            }
                        }else{
                            const float bandLo=hLo-amplitude,bandHi=hHi+amplitude;
                            for(size_t index=begin;index<end;++index){
                                const auto& p=samplesPtr[index];
                                const float d=p.x*nx+p.y*ny+p.z*nz-meniscusPtr[index];
                                if(d<=bandLo){fixedBelow+=p.w;continue;}
                                if(d>bandHi)continue;
                                const float v=d-SurfaceWaveHeight(wavePtr[index],waveWeights);
                                if(v<=hLo)fixedBelow+=p.w;
                                else if(v<=hHi){writePtr[activeCount++]={v,p.w};activeVolume+=p.w;}
                            }
                        }
                    }
                    if(fixedBelow<target&&fixedBelow+activeVolume>=target&&activeCount>0){
                        float low=hLo,high=hHi;
                        double fixedVolume=fixedBelow;
                        const std::pair<float,float>* refineBegin=writePtr;
                        const std::pair<float,float>* refineEnd=writePtr+activeCount;
                        int refineSteps=18;
                        thread_local std::vector<std::pair<float,float>> binScratch;
                        if(activeCount>32&&high>low){
                            constexpr int kBins=64;
                            double weights[kBins]{};
                            const float width=(high-low)*(1.f/float(kBins));
                            const float invWidth=1.f/width;
                            for(size_t i=0;i<activeCount;++i){
                                const auto& item=writePtr[i];
                                const int bin=std::clamp(int((item.first-low)*invWidth),0,kBins-1);
                                weights[bin]+=item.second;
                            }
                            double before=fixedVolume;int bin=0;
                            for(;bin<kBins-1&&before+weights[bin]<target;++bin)before+=weights[bin];
                            const float origin=low;fixedVolume=before;
                            const float binLow=origin+bin*width,binHigh=binLow+width;
                            const float margin=16*std::numeric_limits<float>::epsilon()*
                                std::max({std::abs(origin),std::abs(high),std::abs(width),1.f});
                            const float lower=bin==0?-std::numeric_limits<float>::infinity():binLow-margin;
                            const float upper=bin==kBins-1?std::numeric_limits<float>::infinity():binHigh+margin;
                            binScratch.clear();
                            for(size_t i=0;i<activeCount;++i){
                                const auto& item=writePtr[i];
                                if(item.first>=lower&&item.first<=upper&&
                                   std::clamp(int((item.first-origin)*invWidth),0,kBins-1)==bin){
                                    binScratch.push_back(item);
                                }
                            }
                            refineBegin=binScratch.data();
                            refineEnd=refineBegin+binScratch.size();
                            low=binLow;high=binHigh;
                            refineSteps=12;
                        }
                        for(int i=0;i<refineSteps;++i){
                            const float mid=(low+high)*.5f;
                            double volume=fixedVolume;
                            for(auto it=refineBegin;it!=refineEnd;++it)if(it->first<=mid)volume+=it->second;
                            if(volume<target)low=mid;else high=mid;
                        }
                        height=(low+high)*.5f;
                        solvedFast=true;
                    }
                }
            }
        }
        if(!solvedFast){
            thread_local std::vector<std::pair<float,float>> values;
            values.resize(sampleCount);
            float low=1e30f,high=-1e30f;double total=0;
            auto* outPtr=values.data();
            if(!animated&&cachedMeniscus){
                for(size_t index=0;index<sampleCount;index++){
                    const auto& p=samplesPtr[index];
                    const float v=p.x*nx+p.y*ny+p.z*nz-meniscusPtr[index];
                    outPtr[index]={v,p.w};
                    if(v<low)low=v;
                    if(v>high)high=v;
                    total+=p.w;
                }
            }else if(animated&&cachedWave&&cachedMeniscus){
                for(size_t index=0;index<sampleCount;index++){
                    const auto& p=samplesPtr[index];
                    const float v=p.x*nx+p.y*ny+p.z*nz-SurfaceWaveHeight(wavePtr[index],waveWeights)-meniscusPtr[index];
                    outPtr[index]={v,p.w};
                    if(v<low)low=v;
                    if(v>high)high=v;
                    total+=p.w;
                }
            }else{
                for(size_t index=0;index<sampleCount;index++){
                    const auto& p=samplesPtr[index];
                    const float wave=animated?(cachedWave?SurfaceWaveHeight(wavePtr[index],waveWeights):waveAt({p.x,p.y,p.z})):0.f;
                    const float meniscus=cachedMeniscus?meniscusPtr[index]:MeniscusHeight(c,{p.x,p.y,p.z});
                    const float v=p.x*nx+p.y*ny+p.z*nz-wave-meniscus;
                    outPtr[index]={v,p.w};
                    if(v<low)low=v;
                    if(v>high)high=v;
                    total+=p.w;
                }
            }
            if(fill<=0)height=low-100;else if(fill>=1)height=high+100;else {
                double fixedVolume=0;
                std::array<double,256> weights{};const float width=(high-low)*(1.f/256.f);
                const double target=total*fill;
                thread_local std::vector<std::pair<float,float>> binScratch;
                const std::pair<float,float>* refineBegin=outPtr;
                const std::pair<float,float>* refineEnd=outPtr+sampleCount;
                if(width>0){
                    const float invWidth=1.f/width;
                    for(size_t index=0;index<sampleCount;index++){
                        const auto [v,w]=outPtr[index];
                        int bin=std::clamp(int((v-low)*invWidth),0,255);
                        weights[bin]+=w;
                    }
                    double before=0;int bin=0;
                    for(;bin<255&&before+weights[bin]<target;bin++)before+=weights[bin];
                    const float origin=low;fixedVolume=before;
                    const float binLow=origin+bin*width,binHigh=binLow+width;
                    const float margin=16*std::numeric_limits<float>::epsilon()*
                        std::max({std::abs(origin),std::abs(high),std::abs(width),1.f});
                    const float lower=bin==0?-std::numeric_limits<float>::infinity():binLow-margin;
                    const float upper=bin==255?std::numeric_limits<float>::infinity():binHigh+margin;
                    binScratch.clear();
                    for(size_t index=0;index<sampleCount;index++){
                        const auto& p=outPtr[index];
                        if(p.first>=lower&&p.first<=upper&&std::clamp(int((p.first-origin)*invWidth),0,255)==bin){
                            binScratch.push_back(p);
                        }
                    }
                    refineBegin=binScratch.data();
                    refineEnd=refineBegin+binScratch.size();
                    const float start=low+bin*width;high=start+width;low=start;
                }
                for(int i=0;i<10;i++){const float mid=(low+high)*.5f;double volume=fixedVolume;for(auto it=refineBegin;it!=refineEnd;++it){if(it->first<=mid)volume+=it->second;}if(volume<target)low=mid;else high=mid;}
                height=(low+high)*.5f;
            }
        }
        m.solvedNormal=normal;m.solvedHeight=height;m.solvedFill=fill;m.solvedAmplitude=amplitude;
    }
    c.plane={normal.x,normal.y,normal.z,height};c.waveDetail.w=m.surfaceNoise;c.foam=0;
    timer.End(1);
    // A small per-instance wall history records contact, not merely agitation.
    if(!detail||fill<=0||fill>=1){m.wetFilm.fill(0);c.wetInfo={};}
    else{
        static const auto directions=[](){std::array<Vec,16> result{};for(int k=0;k<16;k++){float a=k*6.283185307f/16;result[k]={std::cos(a),std::sin(a),0};}return result;}();
        float bottom=c.rings[0].x,span=std::max(c.rings[c.ringCount-1].x-bottom,.001f),exposed=0,decay=std::exp(-dt/std::max(c.wetTuning.w,.1f));
        // Brief contact builds continuously; a zero-time solve cannot wet new glass.
        const float contactBlend=-std::expm1(-dt/.06f);
        bool cachedWall=s.wetSamples.size()==256 && s.wetRingCount==c.ringCount && std::memcmp(s.wetRings.data(),c.rings,sizeof(c.rings))==0;
        const bool usedWetBasis=animated&&cachedWall&&m.surface.wallBasis.size()==256;
        // Recheck borderline contact using the direct phase equation.
        const float contactMargin=64*std::numeric_limits<float>::epsilon()*
            (1+s.wetMaxCoordinate+std::abs(height)+(1+m.surface.maxWallPhase+WaveTurn)*amplitude);
        for(int row=0;row<16;row++){
            float z=bottom+span*row/15,rad=cachedWall?0:CavityRadius(c,z)*.98f;
            for(int k=0;k<16;k++){
                const unsigned index=row*16+k;
                const auto wall=cachedWall?s.wetSamples[index]:V4{};
                const Vec q=cachedWall?Vec{wall.x,wall.y,wall.z}:Vec{directions[k].x*rad,directions[k].y*rad,z};
                float wave=0;
                if(animated)wave=usedWetBasis?SurfaceWaveHeight(m.surface.wallBasis[index],waveWeights):
                    waveAt(q);
                const float plane=Dot(q,normal)-height,meniscus=cachedWall?wall.w:MeniscusHeight(c,q);
                float d=plane-wave-meniscus;
                if(usedWetBasis&&std::abs(d)<=contactMargin){
                    d=plane-waveAt(q)-meniscus;
                }
                auto& wet=m.wetFilm[row*16+k];wet=d<=0?wet+(1.f-wet)*contactBlend:wet*decay;if(wet<.001f)wet=0;
                if(d>0)exposed=std::max(exposed,wet);
                auto& packed=c.wetFilm[row*4+k/4];switch(k%4){case 0:packed.x=wet;break;case 1:packed.y=wet;break;case 2:packed.z=wet;break;default:packed.w=wet;break;}
            }
        }
        c.wetInfo={exposed,bottom,15/span,0};
    }
    auto valid=[&](const Particle& p){float r=p.radius;auto q=p.position;if(fill<=0||q.z-r<c.rings[0].x||q.z+r>c.rings[c.ringCount-1].x)return false;
        float inner=MinCavityRadius3(c,q.z,r);
        return Hypot2(q.x,q.y)+r<inner&&(fill>=1||Dot(q,normal)-waveAt(q)+r*(1+c.waveDetail.y)<height);};
    timer.End(2);
    ShakingBubbles(s,m,c,acceleration,up,dt,detail);
    timer.End(3);
    const BubbleFlow bubbleFlow(c,m,up,acceleration);
    if(!detail||s.foamStrength<=0||s.intensity<=0||fill<=0||fill>=1)m.surfaceBubbles.clear();
    // Bounded tangential relaxation distributes foam without vertical stacking.
    // Four small iterations in the 2D tangent plane of normal (mathematically identical to 3D projection).
    if(dt>0&&m.surfaceBubbles.size()>1){
        const size_t n=m.surfaceBubbles.size();
        const float relaxScale=.5f*std::min(dt*30.f,1.f);
        const Vec ref=std::abs(normal.z)<.9f?Vec{0,0,1}:Vec{1,0,0};
        const Vec t1=Normalize(ref-normal*Dot(ref,normal));
        const Vec t2{normal.y*t1.z-normal.z*t1.y,normal.z*t1.x-normal.x*t1.z,normal.x*t1.y-normal.y*t1.x};
        struct Foam2D { float u,v,r,u0,v0; };
        std::array<Foam2D,64> stackPts{};
        std::vector<Foam2D> heapPts;
        Foam2D* pts=stackPts.data();
        if(n>stackPts.size()){heapPts.resize(n);pts=heapPts.data();}
        for(size_t i=0;i<n;++i){
            const auto& b=m.surfaceBubbles[i];
            const float u=Dot(b.position,t1),v=Dot(b.position,t2);
            pts[i]={u,v,b.radius,u,v};
        }
        for(int iteration=0;iteration<4;iteration++){
            for(size_t a=0;a<n;a++){
                auto& pa=pts[a];
                for(size_t b=a+1;b<n;b++){
                    auto& pb=pts[b];
                    const float du=pb.u-pa.u,dv=pb.v-pa.v;
                    const float target=(pa.r+pb.r)*1.02f;
                    const float len2=du*du+dv*dv;
                    if(len2>=target*target)continue;
                    const float length=std::sqrt(len2);
                    float dx,dy;
                    if(length<.00001f){
                        const float angle=float(a*37+b*17)*2.399963f;
                        const Vec seed{std::cos(angle),std::sin(angle),.37f};
                        Vec d=Normalize(seed-normal*Dot(seed,normal));
                        if(Length(d)<.1f)d=Normalize(Vec{normal.z,0,-normal.x});
                        dx=Dot(d,t1);dy=Dot(d,t2);
                    }else{
                        const float invLen=1.f/length;
                        dx=du*invLen;dy=dv*invLen;
                    }
                    const float corr=(target-length)*relaxScale;
                    const float cx=dx*corr,cy=dy*corr;
                    pa.u-=cx;pa.v-=cy;
                    pb.u+=cx;pb.v+=cy;
                }
            }
        }
        for(size_t i=0;i<n;++i){
            const float du=pts[i].u-pts[i].u0,dv=pts[i].v-pts[i].v0;
            if(du!=0.f||dv!=0.f)m.surfaceBubbles[i].position=m.surfaceBubbles[i].position+t1*du+t2*dv;
        }
    }
    auto surfacePoint=[&](Vec q,float radius){
        if(!animated){
            float gap=height-Dot(q,normal);
            return q+normal*(gap-radius*.65f);
        }
        for(int i=0;i<3;i++){
            float delta=height-Dot(q,normal)+waveAt(q)-radius*.65f;
            q=q+normal*delta;
            if(std::abs(delta)<1e-4f)break;
        }
        return q;
    };
    // Single-pass projection for intermediate bisection probes (waves do not move glass radially).
    auto surfacePointProbe=[&](Vec q,float radius){
        float gap=height-Dot(q,normal)+(animated&&amplitude>=.05f?waveAt(q):0.f);
        return q+normal*(gap-radius*.65f);
    };
    auto clearance=[&](Vec q,float extent){
        return MinCavityRadius3(c,q.z,extent)-Hypot2(q.x,q.y)-extent-.002f;
    };
    // Find an interior surface anchor from the authored cavity, including horizontal
    // bottles where intersecting the bottle axis with the plane is ill-conditioned.
    Vec anchor{};float best=-1e30f;
    if(!m.surfaceBubbles.empty())for(int i=1;i<c.ringCount;i++){
        Vec q=surfacePoint({0,0,(c.rings[i-1].x+c.rings[i].x)*.5f},0);
        float room=clearance(q,.01f);
        if(room>best){best=room;anchor=q;}
    }
    float maxCavityRadius=c.rings[0].z;
    if(maxCavityRadius<=0)for(int i=0;i<c.ringCount;i++)maxCavityRadius=std::max(maxCavityRadius,c.rings[i].y);
    const bool uprightAxis=std::abs(normal.z)>.9999f&&std::abs(anchor.x)<1e-4f&&std::abs(anchor.y)<1e-4f;
    const float foamRange=std::abs(normal.z)>.9f?std::max(maxCavityRadius*1.35f,.5f):2*(c.rings[c.ringCount-1].x-c.rings[0].x+maxCavityRadius);
    const int edgeSteps=std::abs(normal.z)>.9f?9:12;
    const float edgeBlend=dt>0?(1-std::exp(-dt*1.8f)):0.f;
    const bool hasFlow=bubbleFlow.energy>=.0001f;
    for(size_t index=0;index<m.surfaceBubbles.size();index++){
        auto& p=m.surfaceBubbles[index];p.age+=dt;
        const float extent=p.radius*1.3f;
        Vec center=animated?surfacePoint(anchor,p.radius):(anchor-normal*(p.radius*.65f));
        const float centerClearance=clearance(center,extent);
        if(centerClearance<0){++m.foamFitRejected;p.age=10;continue;}
        Vec candidate;
        if(dt>0){
            Vec outward=p.position-center;outward=outward-normal*Dot(outward,normal);
            if(Length(outward)<.001f){
                float angle=float(index)*2.399963f;Vec seed{std::cos(angle),std::sin(angle),.37f};
                outward=seed-normal*Dot(seed,normal);
                if(Length(outward)<.1f)outward={normal.z,0,-normal.x};
            }
            outward=Normalize(outward);
            // The target is just inside the actual tilted liquid/cavity intersection.
            float lo=0;
            if(uprightAxis&&!animated){
                // Exact axisymmetric wall clearance on upright settled bottles (0 bisection steps).
                lo=std::max(0.f,centerClearance);
            }else{
                float hi=foamRange;
                for(int step=0;step<edgeSteps;step++){
                    float mid=(lo+hi)*.5f;
                    if(clearance(surfacePointProbe(center+outward*mid,p.radius),extent)>=0)lo=mid;else hi=mid;
                }
            }
            Vec edge=surfacePoint(center+outward*lo,p.radius);
            Vec drift{};
            if(hasFlow){
                drift=bubbleFlow.Current(p.position);drift=drift-normal*Dot(drift,normal);
                // Keep only along-rim current near the wall; no independent perpetual spin.
                float nearEdge=std::clamp(Length(p.position-center)/std::max(lo,.001f),0.f,1.f);
                drift=drift-outward*(Dot(drift,outward)*nearEdge);
            }
            candidate=surfacePoint(p.position+(edge-p.position)*edgeBlend+drift*(dt*.25f),p.radius);
        }else{
            candidate=surfacePoint(p.position,p.radius);
        }
        if(clearance(candidate,extent)<0){
            // Constrain contact rather than killing foam at the wall.
            float a=0,b=1;
            for(int step=0;step<10;step++){
                float t=(a+b)*.5f;Vec q=surfacePointProbe(center+(candidate-center)*t,p.radius);
                if(clearance(q,extent)>=0)a=t;else b=t;
            }
            candidate=surfacePoint(center+(candidate-center)*a,p.radius);
        }
        p.position=candidate;
        p.visibleRadius=p.radius*std::clamp((10-p.age)/2.f,0.f,1.f);
    }
    std::erase_if(m.surfaceBubbles,[](const auto& p){return p.age>=10;});
    timer.End(4);
    if(!detail||(!shotBubbles&&s.intensity<=0)||fill<=0){m.carbCleared+=static_cast<unsigned>(m.bubbles.size());m.bubbles.clear();m.credit=0;m.bubbleSourceValid.fill(false);}else {
        for(auto& p:m.bubbles){
            const Vec previousPosition=p.position;
            if(dt>0){if(s.shakingBubbles>0&&m.flowEnergy>.001f){
                int steps=std::max(1,int(std::ceil(dt*120)));float h=dt/steps;
                for(int step=0;step<steps;step++){
                    Vec current=bubbleFlow.Current(p.position);
                    p.velocity=p.velocity+(current-p.velocity)*(1-std::exp(-h/.012f));
                    p.position=p.position+(up*(s.rise*p.speed)+p.velocity)*h;
                    float maximumRadius=shotBubbles?std::min(radiusMax,p.baseRadius*1.15f):std::max(p.baseRadius,radiusMax);
                    float extent=maximumRadius*BubbleStretchLimit(maximumRadius);
                    float low=c.rings[0].x+extent+.001f,high=c.rings[c.ringCount-1].x-extent-.001f;
                    if(low>=high){++m.carbContain;p.position=previousPosition;p.velocity={};break;}
                    p.position.z=std::clamp(p.position.z,low,high);
                    float inner=MinCavityRadius3(c,p.position.z,extent)-extent-.001f;
                    float radial=Hypot2(p.position.x,p.position.y);
                    if(inner<=0){++m.carbContain;p.position=previousPosition;p.velocity={};break;}
                    if(radial>inner){Vec n{p.position.x/radial,p.position.y/radial,0};p.position.x=n.x*inner;p.position.y=n.y*inner;p.velocity=p.velocity-n*std::max(0.f,Dot(p.velocity,n));}
                }
                if(p.age<=20)DeformBubble(p,bubbleFlow,p.speed*13,m.time,dt);
            }else {p.position=p.position+up*(s.rise*p.speed*dt);p.velocity={};p.stretch=1;p.stretchVelocity=0;}}
            // Constrain the cavity in both quiet and agitated motion.
            const float ownRadius=std::min(radiusMax,p.baseRadius*1.15f);
            const float extent=shotBubbles?ownRadius*(s.shakingBubbles>0&&m.flowEnergy>.001f?BubbleStretchLimit(ownRadius):1.f):radiusMax*BubbleStretchLimit(radiusMax);
            float lo=c.rings[0].x+extent+.001f,hi=c.rings[c.ringCount-1].x-extent-.001f;
            if(lo<hi){
                p.position.z=std::clamp(p.position.z,lo,hi);
                float inner=MinCavityRadius3(c,p.position.z,extent)-extent-.001f;
                float radial=Hypot2(p.position.x,p.position.y);
                if(inner<=0){p.position=previousPosition;p.velocity={};++m.carbContain;}
                else if(radial>inner){p.position.x*=inner/radial;p.position.y*=inner/radial;p.velocity={};}
            }else {p.position=previousPosition;p.velocity={};++m.carbContain;}
            p.age+=dt;
            float grown=std::min(radiusMax,p.baseRadius*(1+.15f*std::min(p.age/3,1.f)));
            float birth=std::clamp(p.age/.2f,0.f,1.f);
            // Skip wave evaluation when the bubble is well below the lowest possible wave trough.
            const float shapeBound=s.shakingBubbles>0&&m.flowEnergy>.001f?BubbleStretchLimit(grown):1.f;
            const float planeGap=height-Dot(p.position,normal);
            const float surfaceThreshold=std::max(.65f*p.radius,grown*shapeBound);
            const float surface=(animated&&planeGap-amplitude<=surfaceThreshold)?(planeGap+waveAt(p.position)):planeGap;
            if(surface<=.65f*p.radius && RetainSurfaceBubble(s,m,p.position,p.radius)){++m.carbTransfer;p.age=21;p.radius=0;continue;}
            // Shrink near the free surface instead of abruptly removing a full ring.
            float pop=fill>=1?1.f:std::clamp(surface/std::max(grown*shapeBound,.001f),0.f,1.f);
            if(s.foamStrength>0 && s.intensity>0 && m.surfaceBubbles.size()<m.bubbleLimits.foam && surface>0)pop=1.f;
            // Rate-limit shrinking when a wave crosses a whole group.
            const float target=grown*(.4f+.6f*birth)*pop;
            if(target<p.radius){p.radius=std::max(target,p.radius-dt*grown/.15f);continue;}
            p.radius=grown*(.4f+.6f*birth)*pop;
        }
        std::erase_if(m.bubbles,[&](const auto& p){if(p.age>20){if(p.age<21)++m.carbExpiry;return true;}
            if(p.radius<.001f){++m.carbTiny;return true;}
            return false;});
        // Independent fixed slots: births never evict another category.
        const int cap=int(m.bubbleLimits.carbonation);
        if(!shotBubbles)m.credit+=dt*s.intensity*(s.baseline+s.movement*m.activity*(held?2.f:1.f));int spawn=std::min(cap-int(m.bubbles.size()),int(m.credit));m.credit-=std::floor(m.credit);
        std::uniform_real_distribution<float> random(0,1);
        auto sample=[&](){auto q=s.samples[std::min(s.samples.size()-1,size_t(random(m.random)*s.samples.size()))];return Vec{q.x,q.y,q.z};};
        if(shotBubbles){
            // Canonical tank axis, just above the bottom feed opening. Reject
            // uncovered sources rather than making bubbles appear in the air.
            const auto& cfg=shotConfig;
            const unsigned perShot=cfg.bigCount+cfg.smallCount;
            const unsigned births=std::min(24u,m.pendingShots*perShot);
            for(unsigned i=0;i<births&&m.bubbles.size()<m.bubbleLimits.carbonation;++i){
                const unsigned slot=i%perShot;const bool big=slot<cfg.bigCount;
                const unsigned groupIndex=big?slot:slot-cfg.bigCount;
                float angle=6.2831853f*groupIndex/std::max(1u,big?cfg.bigCount:cfg.smallCount);
                float lo=big?cfg.bigRadiusMin:cfg.smallRadiusMin,hi=big?cfg.bigRadiusMax:cfg.smallRadiusMax;
                float radius=lo+(hi-lo)*random(m.random);
                // Separate the larger spheres around the inlet plume so they do
                // not visually merge into one bubble. Small bubbles start below.
                float spread=big?.36f:.14f;if(!big)angle+=1.0471976f;
                Vec source{spread*std::cos(angle),spread*std::sin(angle),c.rings[0].x+(big?.85f:.45f)+.05f*(i%3)};
                float slow=big?cfg.bigSpeedMin:cfg.smallSpeedMin,fast=big?cfg.bigSpeedMax:cfg.smallSpeedMax;
                Particle particle{source,radius,slow+(fast-slow)*random(m.random),0,radius};
                if(valid(particle))m.bubbles.push_back(particle);
            }
            spawn=0;m.credit=0;
        }
        for(int i=0;i<spawn;i++){
            unsigned site=std::min(3u,unsigned(random(m.random)*4));
            // Recurring sites make trails. Re-select when tilting uncovers a site;
            // choose lower valid samples without a per-frame scan of the cavity.
            Particle source{m.bubbleSources[site],s.radiusMax,1,0};
            if(!m.bubbleSourceValid[site]||!valid(source)){
                m.bubbleSourceValid[site]=false;float lowest=1e30f;
                for(int candidate=0;candidate<12;candidate++){
                    Vec q=sample();Particle test{q,s.radiusMax,1,0};float level=Dot(q,up);
                    if(valid(test)&&level<lowest){lowest=level;m.bubbleSources[site]=q;m.bubbleSourceValid[site]=true;}
                }
            }
            for(int attempt=0;attempt<12;attempt++){
                bool trail=m.bubbleSourceValid[site]&&random(m.random)>(.15f+.7f*m.activity);
                Vec q=trail?m.bubbleSources[site]:sample();
                float size=.65f+.35f*random(m.random);
                float radius=s.radiusMax;
                Particle particle{q,radius*.4f,.7f+.6f*size,0,radius};
                if(valid(particle)){m.bubbles.push_back(particle);break;}
            }
        }
    }
    m.pendingShots=0; // Consume once, including dry/culled/zero-quota draws.
    timer.End(5);
    // Independent caps: 64 agitation + 64 foam + 128 carbonation = 256
    // Screen/distance submission budgets remain independently applied per category.
    c.shakingCount=int(m.shaking.size());c.surfaceCount=int(m.surfaceBubbles.size());c.carbonationCount=int(m.bubbles.size());
    c.bubbleCount=0;
    for(const auto& p:m.shaking){int k=c.bubbleCount++;c.bubbles[k]={p.position.x,p.position.y,p.position.z,p.radius};c.bubbleShape[k]={p.shapeAxis.x,p.shapeAxis.y,p.shapeAxis.z,p.stretch};}
    for(const auto& p:m.surfaceBubbles){int k=c.bubbleCount++;c.bubbles[k]={p.position.x,p.position.y,p.position.z,p.visibleRadius};c.bubbleShape[k]={normal.x,normal.y,normal.z,-.65f};}
    for(const auto& p:m.bubbles){int k=c.bubbleCount++;c.bubbles[k]={p.position.x,p.position.y,p.position.z,p.radius};if(s.shakingBubbles>0&&m.flowEnergy>.001f)c.bubbleShape[k]={p.shapeAxis.x,p.shapeAxis.y,p.shapeAxis.z,p.stretch};else c.bubbleShape[k]={};}
    if(c.gradientInfo.x>=2){
        float bottom=1e30f,radial=Hypot2(c.plane.x,c.plane.y);
        for(int i=0;i<c.ringCount;i++)bottom=std::min(bottom,c.plane.z*c.rings[i].x-radial*c.rings[i].y);
        c.gradientInfo.y=bottom;c.gradientInfo.z=1/std::max(c.plane.w-bottom,.001f);
    }
    ApplyDetailDistance(c,detail);
    timer.End(6);
}
}



