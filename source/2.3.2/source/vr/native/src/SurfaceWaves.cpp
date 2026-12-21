#include "SurfaceWaves.h"
#include <DirectXMath.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <span>

namespace nuka {
namespace {
constexpr double Pi=3.141592653589793;
// Split reference: keep 3.35/9.5 for wave/slosh speeds so narrow FO4 bottles
// stay calm, and use Skyrim's Alto Wine 7.0366/9.8622 for cavity height & decay scaling.
constexpr float ReferenceSpeedRadius=3.35f,ReferenceSpeedDepth=9.5f;
constexpr float ReferenceScaleRadius=7.0366f,ReferenceScaleDepth=9.8622f;
constexpr std::array<Vec,3> Directions{{{.8f,.6f,0},{-.48f,.64f,.6f},{.36f,-.48f,.8f}}};
constexpr float Spacing[]{2.6f/.8f,4.498f/.6f,6.11f/4};
constexpr float Speeds[]{3*.607955f*5,-5.1f*.607955f*10,4.2f*.607955f*10};
constexpr float Decays[]{10.f/2.302585093f,10.f/2.302585093f,15.f/2.302585093f};

Vec Cross(Vec a,Vec b) {
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}

// Locate the flat, equal-volume section with the same cavity samples as the
// liquid solver. A narrow histogram interpolates enough for wave sizing.
float SectionHeight(const Settings& s,Vec up,float lateral) {
    constexpr int Bins=256;
    float low=std::numeric_limits<float>::infinity(),high=-low;
    for(int i=0;i<s.base.ringCount;++i){
        const auto ring=s.base.rings[i];
        low=std::min(low,ring.x*up.z-ring.y*lateral);
        high=std::max(high,ring.x*up.z+ring.y*lateral);
    }
    const float width=(high-low)/Bins;
    if(width<=0)return low;
    std::array<double,Bins> weights{};
    const float inverseWidth=1/width;
    double volume=0;
    for(const auto p:s.samples){
        const float projected=p.x*up.x+p.y*up.y+p.z*up.z;
        const int bin=std::clamp(int((projected-low)*inverseWidth),0,Bins-1);
        weights[bin]+=p.w;
        volume+=p.w;
    }
    const double target=volume*s.fill;
    const double roundoff=4*std::numeric_limits<double>::epsilon()*s.samples.size()*volume;
    double before=0;
    for(int i=0;i<Bins;++i){
        if(weights[i]==0)continue;
        const double after=before+weights[i];
        if(std::abs(after-target)<=roundoff){
            int next=i+1;
            while(next<Bins&&weights[next]==0)++next;
            return low+(i+1+next)*.5f*width;
        }
        if(after>target)return low+(i+float((target-before)/weights[i]))*width;
        before=after;
    }
    return high;
}

// Clip a parameter interval to the nonnegative side of a linear function.
bool Clip(double value,double slope,double& low,double& high) {
    if(slope>0)low=std::max(low,-value/slope);
    else if(slope<0)high=std::min(high,-value/slope);
    else if(value<0)return false;
    return low<=high;
}

// The depth ray from the symmetric section center lies in the axial plane.
// Clip it against each ring segment and keep the connected piece at the center.
float SectionDepth(const Constants& c,Vec center,Vec up,Vec horizontal,float lateral) {
    std::array<std::pair<double,double>,15> intervals{};
    unsigned count=0;
    const double x=Dot(center,horizontal),z=center.z;
    const double extent=c.rings[c.ringCount-1].x-c.rings[0].x+2*c.rings[0].z;
    for(int i=1;i<c.ringCount;++i){
        const auto a=c.rings[i-1],b=c.rings[i];
        double low=0,high=extent;
        if(!Clip(z-a.x,-up.z,low,high)||!Clip(b.x-z,up.z,low,high))continue;
        const double taper=(b.y-a.y)/(b.x-a.x);
        const double radius=a.y+(z-a.x)*taper,radiusRate=-up.z*taper;
        if(Clip(radius-x,radiusRate+lateral,low,high)&&
           Clip(radius+x,radiusRate-lateral,low,high))intervals[count++]={low,high};
    }
    std::sort(intervals.begin(),intervals.begin()+count);
    double depth=0;
    for(unsigned i=0;i<count;++i){
        if(intervals[i].first>depth+extent*1e-6)break;
        depth=std::max(depth,intervals[i].second);
    }
    return float(depth);
}

float ImpactBoost(float energy) {
    const float t=std::clamp((energy-.25f)/.75f,0.f,1.f);
    return 1+.6f*t*t*(3-2*t);
}

void BuildBasis(std::span<const V4> points,const std::array<Vec,3>& vectors,
    std::vector<WaveBasis>& output,float* maxPhase=nullptr)
{
    using namespace DirectX;
    const auto x=XMVectorSet(vectors[0].x,vectors[1].x,vectors[2].x,0);
    const auto y=XMVectorSet(vectors[0].y,vectors[1].y,vectors[2].y,0);
    const auto z=XMVectorSet(vectors[0].z,vectors[1].z,vectors[2].z,0);
    output.resize(points.size());
    if(maxPhase)*maxPhase=0;
    for(size_t i=0;i<points.size();++i){
        const auto p=points[i];
        const auto phase=XMVectorMultiplyAdd(z,XMVectorReplicate(p.z),
            XMVectorMultiplyAdd(y,XMVectorReplicate(p.y),XMVectorScale(x,p.x)));
        XMVECTOR sinPhase,cosPhase;
        XMVectorSinCos(&sinPhase,&cosPhase,phase);
        XMFLOAT4A s,c;
        XMStoreFloat4A(&s,sinPhase);
        XMStoreFloat4A(&c,cosPhase);
        output[i]={s.x,c.x,s.y,c.y,s.z,c.z};
        if(maxPhase)*maxPhase=std::max({*maxPhase,std::abs(XMVectorGetX(phase)),
            std::abs(XMVectorGetY(phase)),std::abs(XMVectorGetZ(phase))});
    }
}

void RefreshSection(const Settings& s,SurfaceWaveMotion& w,Vec up) {
    w.section=MeasureSurfaceSection(s,up);
    w.up=up;
    w.fill=s.fill;
    w.age=0;
    w.ringCount=s.base.ringCount;
    std::copy_n(s.base.rings,16,w.rings.begin());
    auto tangent=w.tangent-up*Dot(w.tangent,up);
    if(Length(tangent)<.05f){
        const Vec axis=std::abs(up.x)<.8f?Vec{1,0,0}:Vec{0,1,0};
        tangent=axis-up*Dot(axis,up);
    }
    w.tangent=Normalize(tangent);
    const Vec bitangent=Cross(up,w.tangent);
    if(w.section.area<=0||w.section.depth<=0){
        w.sloshRate=1.f;
        w.sloshDecay=1.f;
        w.volumeBasis.clear();
        w.wallBasis.clear();
        return;
    }
    const auto& section=w.section;
    const float radius=std::sqrt(section.area/float(Pi));
    for(int i=0;i<3;++i){
        const auto d=Directions[i];
        const Vec direction=w.tangent*d.x+bitangent*d.y;
        const Vec scaled=section.along*(Dot(direction,section.along)/std::max(section.alongRadius,.01f))+
            section.across*(Dot(direction,section.across)/std::max(section.acrossRadius,.01f));
        w.vectors[i]=(scaled+up*(d.z/std::max(radius,.01f)))*Spacing[i];
        const float spanRadius=std::hypot(d.x,d.y)/std::max(Length(scaled),.00001f);
        const float k=Spacing[i]/spanRadius,k0=Spacing[i]/ReferenceSpeedRadius;
        w.rate[i]=std::sqrt(k*std::tanh(k*section.depth)/std::max(k0*std::tanh(k0*ReferenceSpeedDepth),1e-8f));
        const float width=std::max(spanRadius/ReferenceScaleRadius,.001f);
        const float depth=std::max(section.depth/ReferenceScaleDepth,.001f);
        w.decay[i]=std::clamp(std::pow(width,.75f)*std::sqrt(depth),.1f,5.f);
    }
    constexpr float sloshDx=.8669063f,sloshDy=-.4982839f;
    const float sloshR=1.f/std::sqrt(
        (sloshDx*sloshDx)/std::max(section.alongRadius*section.alongRadius,.0001f)+
        (sloshDy*sloshDy)/std::max(section.acrossRadius*section.acrossRadius,.0001f));
    const float ks=1.841f/sloshR,ks0=1.841f/ReferenceSpeedRadius;
    w.sloshRate=std::sqrt(ks*std::tanh(ks*section.depth)/std::max(ks0*std::tanh(ks0*ReferenceSpeedDepth),1e-8f));
    const float sloshW=std::max(sloshR/ReferenceScaleRadius,.001f);
    const float sloshD=std::max(section.depth/ReferenceScaleDepth,.001f);
    w.sloshDecay=std::clamp(std::pow(sloshW,.75f)*std::sqrt(sloshD),.1f,5.f);
    BuildBasis(s.samples,w.vectors,w.volumeBasis);
    BuildBasis(s.wetSamples,w.vectors,w.wallBasis,&w.maxWallPhase);
}
}

SurfaceSection MeasureSurfaceSection(const Settings& s,Vec up) {
    SurfaceSection section{};
    if(s.base.ringCount<2||s.samples.empty()||s.fill<=0||s.fill>=1)return section;
    const auto& c=s.base;
    const float lateral=std::hypot(up.x,up.y);
    const double height=SectionHeight(s,up,lateral);
    if(lateral<.0001f){
        const float z=float(height/up.z);
        const float r=CavityRadius(c,z);
        section.center={0,0,z};
        section.alongRadius=section.acrossRadius=r;
        section.area=float(Pi)*r*r;
        section.depth=up.z>0?z-c.rings[0].x:c.rings[c.ringCount-1].x-z;
        return section;
    }
    const Vec horizontal{up.x/lateral,up.y/lateral,0};
    section.along={horizontal.x*up.z,horizontal.y*up.z,-lateral};
    section.across={-horizontal.y,horizontal.x,0};
    double minimum=std::numeric_limits<double>::infinity(),maximum=-minimum;
    double maxHalfWidthSquared=0,area=0,firstMoment=0;
    constexpr double nodes[]{-.9602898565,-.7966664774,-.5255324099,-.1834346425,
        .1834346425,.5255324099,.7966664774,.9602898565};
    constexpr double weights[]{.1012285363,.2223810345,.3137066459,.3626837834,
        .3626837834,.3137066459,.2223810345,.1012285363};
    for(int i=1;i<c.ringCount;++i){
        const auto a=c.rings[i-1],b=c.rings[i];
        const double dz=b.x-a.x,dr=b.y-a.y;
        const double x=(height-up.z*a.x)/lateral,dx=-up.z*dz/lateral;
        double low=0,high=1;
        if(!Clip(a.y-x,dr-dx,low,high)||!Clip(a.y+x,dr+dx,low,high)||high<=low)continue;
        const auto widthSquared=[&](double t){
            const double radius=a.y+dr*t,offset=x+dx*t;
            return (radius-offset)*(radius+offset);
        };
        minimum=std::min(minimum,a.x+dz*low);
        maximum=std::max(maximum,a.x+dz*high);
        const double quadratic=dr*dr-dx*dx;
        maxHalfWidthSquared=std::max({maxHalfWidthSquared,widthSquared(low),widthSquared(high)});
        if(quadratic<0){
            const double peak=(x*dx-a.y*dr)/quadratic;
            if(peak>low&&peak<high)maxHalfWidthSquared=std::max(maxHalfWidthSquared,widthSquared(peak));
        }
        // Integrate the disk chords cut by the liquid plane over this ring.
        const double middle=(low+high)*.5,half=(high-low)*.5;
        for(size_t sample=0;sample<std::size(nodes);++sample){
            const double t=middle+half*nodes[sample];
            const double strip=2*dz*half*weights[sample]*std::sqrt(std::max(widthSquared(t),0.0))/lateral;
            area+=strip;
            firstMoment+=strip*(a.x+t*dz);
        }
    }
    if(area<=0)return section;
    const double centerZ=firstMoment/area;
    section.center=horizontal*float((height-up.z*centerZ)/lateral)+Vec{0,0,float(centerZ)};
    section.alongRadius=float((maximum-minimum)/(2*lateral));
    section.acrossRadius=float(std::sqrt(maxHalfWidthSquared));
    section.area=float(area);
    section.depth=SectionDepth(c,section.center,up,horizontal,lateral);
    return section;
}

void EnsureSurfaceSection(const Settings& s,Motion& m,Vec bottleUp) {
    auto& w=m.surface;
    if(s.fill<=0||s.fill>=1)return;
    if(w.ringCount!=s.base.ringCount||w.fill!=s.fill||
        std::memcmp(w.rings.data(),s.base.rings,sizeof(s.base.rings))!=0) {
        RefreshSection(s,w,bottleUp);
    }
}

void SeedSurfaceWaves(SurfaceWaveMotion& waves,std::uint32_t seed) {
    for(auto& phase:waves.phase){
        seed+=0x9e3779b9u;
        auto hash=seed;
        hash=(hash^(hash>>16))*0x85ebca6bu;
        hash=(hash^(hash>>13))*0xc2b2ae35u;
        hash^=hash>>16;
        phase=float(hash>>8)*(WaveTurn/16777216.f)-WaveTurn*.5f;
    }
    // Keep nearby moving bottles from rebuilding their sample bases in lockstep.
    waves.refreshInterval=.075f+.05f*(waves.phase[0]/WaveTurn+.5f);
}

void UpdateSurfaceWaves(const Settings& s,Motion& m,Constants& c,
    Vec bottleUp,float excitation,float dt,float motionWeight)
{
    auto& w=m.surface;
    c.wave={0,0,m.time,0};
    c.waveDetail={};
    if(excitation<.0001f&&w.energy[0]==0&&w.energy[1]==0&&w.energy[2]==0)return;
    const bool visible=s.fill>0&&s.fill<1&&motionWeight>0;
    w.age+=dt;
    const float tilt=Length(w.up-bottleUp);
    if(visible&&(w.ringCount!=s.base.ringCount||w.fill!=s.fill||
        std::memcmp(w.rings.data(),s.base.rings,sizeof(s.base.rings))!=0||
        (tilt>.015f&&(w.age>=w.refreshInterval||tilt>.25f))))RefreshSection(s,w,bottleUp);
    if(dt>0){
        for(int i=0;i<3;++i){
            w.energy[i]=std::max(excitation,w.energy[i]*std::exp(-dt/(Decays[i]*w.decay[i])));
            if(w.energy[i]<.0001f)w.energy[i]=0;
            w.phase[i]=std::remainder(w.phase[i]+dt*Speeds[i]*w.rate[i],WaveTurn);
        }
        m.fineRippleDrive=std::max(excitation,m.fineRippleDrive*std::exp(-dt/(.35f*w.decay[1])));
        if(m.fineRippleDrive<.0001f)m.fineRippleDrive=0;
    }
    if(!visible||w.section.area<=0||w.section.depth<=0)return;
    const float radius=std::sqrt(w.section.area/float(Pi));
    float amplitude[]{.09f*1.1f*radius*w.energy[0]*ImpactBoost(w.energy[0]),
        .55f*.09f*.8f*radius*(.65f*w.energy[1]+.35f*std::min(m.fineRippleDrive,w.energy[1]))*
            ImpactBoost(w.energy[1]),
        .055f*1.1f*radius*w.energy[2]};
    float gain=std::min(1.f,radius/ReferenceScaleRadius)*std::min(1.f,w.section.depth/ReferenceScaleDepth);
    const float peak=(amplitude[0]+amplitude[1]+amplitude[2])*gain;
    const float knee=.15f*w.section.depth;
    if(gain<1&&peak>knee)
        gain*=(knee+knee*(-std::expm1(-(peak-knee)/knee)))/peak;
    gain*=motionWeight;
    float roughness=0;
    for(int i=0;i<3;++i){
        const auto k=w.vectors[i];
        c.waveModes[i]={k.x,k.y,k.z,std::remainder(w.phase[i]-Dot(k,w.section.center),WaveTurn)};
        amplitude[i]*=gain;
        const float slope=Length(k)*amplitude[i];
        c.waveDetail.y+=slope;
        roughness+=slope*slope;
    }
    c.wave.x=amplitude[0];
    c.wave.y=amplitude[2];
    c.waveDetail.x=amplitude[1];
    c.waveDetail.z=std::sqrt(roughness);
}
}
