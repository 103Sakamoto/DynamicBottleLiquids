#include "SunShadowBounds.h"
#include "PCH.h"
#include "BottleFrame.h"
#include "Renderer.h"
#include "NativeOptics.h"
#include "WorldDirection.h"
#include "AdaptiveQuality.h"
#include "SettledTilt.h"
#include "ShakeMotion.h"
#include "BottleShapeName.h"
#include "DrinkingSession.h"
#include "SceneBubbleBudget.h"
#ifdef DBL_FALLOUT_VR
#include "VrHooks.h"
#endif
#include <atomic>
namespace nuka {
namespace {
std::atomic_bool resetRequested{};
inline void RetireOwner(RE::NiPointer<RE::BSGeometry>& owner){
#ifdef DBL_FALLOUT_VR
    vr::DeferGeometryRelease(owner);
#else
    owner.reset();
#endif
}
struct Instance {
    RE::NiPointer<RE::BSGeometry> owner;
    Motion motion;
    Constants constants,previous,output;
    const DrinkProfile* selectedProfile=nullptr;
    int raySteps=96;bool detail=true;float interval=0,motionWeight=-1;
    Vec position{},velocity{},shakeAxis{};
    EmissionTracker emissionTracker;
    double time{};
    std::uint32_t frame=~0u;
    float pixels=1e6f,distance=0.f;
    bool held=false;
    BubbleLimits activeLimits{};
};
struct LodEntry {
    RE::NiPointer<RE::BSGeometry> owner;
    DistanceLod state;
    SettledTiltCache tilt;
    int8_t coldState=-1; // -1 unknown, 0 warm, 1 ice-cold
};
struct DrinkingEntry {
    std::vector<const RE::NiAVObject*> ancestry;
    DrinkingSession session;
    double time=0;
    std::uint32_t frame=~0u;
};
// Heap-allocated so CRT atexit never destroys NiPointer<BSGeometry> after Havok shutdown.
auto& instances = *new std::unordered_map<RE::BSGeometry*,Instance>;
auto& distanceLods = *new std::unordered_map<RE::BSGeometry*,LodEntry>;
auto& drinkingSessions = *new std::unordered_map<RE::BSGeometry*,DrinkingEntry>;

void CleanInstances(double now){
    static double next=0;if(now<next)return;next=now+.5;
    for(auto it=instances.begin();it!=instances.end();){
        if(now-it->second.time>2){RetireOwner(it->second.owner);it=instances.erase(it);}
        else ++it;
    }
    for(auto it=distanceLods.begin();it!=distanceLods.end();){
        if(now-it->second.state.time>2){RetireOwner(it->second.owner);it=distanceLods.erase(it);}
        else ++it;
    }
    std::erase_if(drinkingSessions,[&](const auto& item){return now-item.second.time>5;});
}
void EvictStalestInstance(){
    auto oldest=instances.begin();
    for(auto it=instances.begin();it!=instances.end();++it)
        if(it->second.time<oldest->second.time)oldest=it;
    RetireOwner(oldest->second.owner);
    instances.erase(oldest);
}
void EvictStalestLod(){
    auto oldest=distanceLods.begin();
    for(auto it=distanceLods.begin();it!=distanceLods.end();++it)
        if(it->second.state.time<oldest->second.state.time)oldest=it;
    RetireOwner(oldest->second.owner);
    distanceLods.erase(oldest);
}
void UpdateSceneBubbleQuotas(std::uint32_t frame){
    static std::uint32_t budgetFrame=~0u;
    if(budgetFrame==frame)return;
    budgetFrame=frame;
    static std::vector<BubbleBudgetRequest> requests;
    requests.clear();
    for(auto& [geom,inst]:instances){
        if(!inst.owner||frame-inst.frame>2)continue;
        requests.push_back({reinterpret_cast<std::uintptr_t>(geom),inst.pixels,inst.distance,inst.held,BubbleLimits{},BubbleLimits{},&inst.activeLimits});
    }
    if(requests.empty())return;
    AllocateSceneBubbles(requests);
}
bool IsNameColdBottle(RE::BSGeometry* geometry){
    if(!geometry||!geometry->name.c_str())return false;
    const auto name=BottleShapeName(geometry->name.c_str());
    return name.starts_with("DynamicBottleLiquids:")&&(name.ends_with("icecold")||name.ends_with("_cold"));
}
std::optional<float> UpdateDrinkingFill(RE::BSGeometry* geometry,const Settings& settings,Vec up,double now,std::uint32_t frame){
    if(!geometry||!geometry->name.c_str()||!IsDrinkingProp(geometry->name.c_str()))return std::nullopt;
    auto it=drinkingSessions.find(geometry);
    if(it!=drinkingSessions.end()&&!SameAttachment<RE::NiAVObject>(geometry,it->second.ancestry)){
        drinkingSessions.erase(it);it=drinkingSessions.end();
    }
    if(it==drinkingSessions.end()){
        if(drinkingSessions.size()>=16)drinkingSessions.clear();
        DrinkingEntry created;
        for(const RE::NiAVObject* n=geometry;n&&created.ancestry.size()<64;n=n->parent)created.ancestry.push_back(n);
        created.session=DrinkingSession(settings.fill);
        created.time=now;created.frame=frame;
        it=drinkingSessions.emplace(geometry,std::move(created)).first;
        return it->second.session.remaining;
    }
    if(it->second.frame!=frame){
        const float dt=float(now-it->second.time);
        it->second.session.Update(up.z,dt);
        it->second.time=now;it->second.frame=frame;
    }
    return it->second.session.remaining;
}
Vec Canonical(const Settings& s,Vec v){const auto* m=s.base.matrix;return {m[0]*v.x+m[1]*v.y+m[2]*v.z,m[4]*v.x+m[5]*v.y+m[6]*v.z,m[8]*v.x+m[9]*v.y+m[10]*v.z};}
const Constants& Update(const DrinkProfile& drink,RE::BSGeometry* g,std::uint32_t frame,bool detail,float pixels,float distance,bool held,const CarryFrame& carry,float motionWeight,double now){
    const auto& settings=drink.settings;
    CleanInstances(now);
    UpdateSceneBubbleQuotas(frame);
    if(!instances.contains(g)&&instances.size()>=128)EvictStalestInstance();
    auto& i=instances[g];
    if(i.selectedProfile!=&drink){
        RetireOwner(i.owner);
        i=Instance{};i.selectedProfile=&drink;
    }
    if(i.owner&&i.frame==frame)return i.output;
    const auto& world=g->world;Vec position{world.translate.x,world.translate.y,world.translate.z};
    auto up=Normalize(Canonical(settings,WorldToMeshDirection(world.rotate,{0,0,1})));float dt=float(now-i.time);
    auto shakeAxis=Normalize(Canonical(settings,WorldToMeshDirection(world.rotate,{1,0,0})));
    const auto drinkFill=UpdateDrinkingFill(g,settings,up,now,frame);
    SimulationOverrides overrides{};
    const SimulationOverrides* overridesPtr=nullptr;
    if(drinkFill){overrides.hasFill=true;overrides.fill=*drinkFill;overridesPtr=&overrides;}
    bool reset=!i.owner||dt>.25f||Length(position-i.position)>256;
    bool moved=reset||Length(position-i.position)>.25f||Length(up-i.motion.lastUp)>.015f||
        (settings.shakingBubbles>0&&Length(shakeAxis-i.shakeAxis)>.015f);
    float interval=SimulationInterval(pixels,moved);
    i.raySteps=RayQuality(pixels,i.raySteps);
    if(reset){
        i.motion=Motion{};i.motion.lastUp=up;i.velocity={};i.shakeAxis=shakeAxis;i.emissionTracker={};dt=0;
        const auto seed=reinterpret_cast<std::uintptr_t>(g);
        const auto seed32=static_cast<std::uint32_t>(seed^(seed>>32));
        i.motion.shakeRandom.seed(seed32);
        SeedSurfaceWaves(i.motion.surface,seed32);
        i.activeLimits=BubbleLimits{};
    }
    i.motion.bubbleLimits=i.activeLimits;
    bool changedWeight=motionWeight!=i.motionWeight;
    if(reset||detail!=i.detail||changedWeight||interval==0||dt>=interval){
        Vec acceleration{};
        i.motion.shakeOmega=!reset?ShakeRotation(i.shakeAxis,i.motion.lastUp,shakeAxis,up,dt):Vec{};
        i.motion.shakeAngularSpeed=Length(i.motion.shakeOmega);
        // Only emission uses the carrying frame. World-space acceleration,
        // physical slosh and corrected rendering transforms stay untouched.
        Vec emissionX=shakeAxis,emissionUp=up,emissionPosition=position,emissionVertical{0,0,1};bool emissionFrame=true;
        if(held){
            emissionFrame=carry.valid;
            if(carry.valid){
                const auto& r=carry.rotation;
                emissionX=Normalize(Canonical(settings,WorldToMeshDirection(world.rotate,{r[0].x,r[0].y,r[0].z})));
                emissionUp=Normalize(Canonical(settings,WorldToMeshDirection(world.rotate,{r[2].x,r[2].y,r[2].z})));
                emissionPosition=CarryPosition(carry,position);
                emissionVertical=WorldToMeshDirection(r,{0,0,1});
            }
        }
        emissionFrame=emissionFrame&&std::isfinite(emissionX.x+emissionX.y+emissionX.z+
            emissionUp.x+emissionUp.y+emissionUp.z+emissionPosition.x+emissionPosition.y+emissionPosition.z);
        float metricScale=Length(Canonical(settings,WorldToMeshDirection(world.rotate,{0,0,1})))/std::max(std::abs(world.scale),.0001f);
        i.emissionTracker.Sample(i.motion,emissionX,emissionUp,emissionPosition,emissionVertical,
            metricScale,dt,held,emissionFrame&&!reset,held?carry.identity:nullptr,held?carry.originIdentity:nullptr);
        if(!reset&&dt>.00001f){Vec velocity=(position-i.position)*(1/dt);acceleration=Canonical(settings,WorldToMeshDirection(world.rotate,(velocity-i.velocity)*(1/dt)))*(1/std::max(std::abs(world.scale),.0001f));i.velocity=velocity;}
        const bool snapPrevious=reset||detail!=i.detail||changedWeight||interval==0;
        if(!snapPrevious)CopyLiveConstants(i.previous,i.constants);
        // Account for the complete elapsed interval despite Simulate's 50ms clamp.
        int steps=std::max(1,int(std::ceil(dt/.05f)));
        i.motion.restWorldThreshold=.1f;
        i.motion.worldScale=1.f/std::max(metricScale,.0001f);
        for(int step=0;step<steps;step++){
            SimulateInto(i.constants,settings,i.motion,acceleration,up,dt/steps,detail,held,motionWeight,nullptr,overridesPtr);
        }
        if(snapPrevious&&interval>0)CopyLiveConstants(i.previous,i.constants);
        i.motionWeight=motionWeight;
        i.position=position;i.shakeAxis=shakeAxis;i.time=now;i.detail=detail;
    }
    i.interval=interval;i.pixels=pixels;i.distance=distance;i.held=held;
    if(interval>0){i.output=InterpolateSimulation(i.previous,i.constants,float(now-i.time)/interval);}
    else CopyLiveConstants(i.output,i.constants);
    i.output.wave.w=float(i.raySteps);i.frame=frame;
    if(i.owner.get()!=g){RetireOwner(i.owner);i.owner=RE::NiPointer<RE::BSGeometry>(g);}
    return i.output;
}
// Evaluate actual engine illumination, never the Effect material's PropertyColor.
V4 IncidentLight(const BottleDrawInputs& in,Constants& c){
    for(int i=0;i<4;i++){c.surfaceDirection[i]={};c.surfaceLight[i]={};}
    auto surface=[&](Vec direction,Vec rgb,bool isSun=false){
        float power=std::max({rgb.x,rgb.y,rgb.z});
        if(!std::isfinite(power)||power<=0||Length(direction)<1e-5f)return;
        direction=Normalize(direction);
        for(int i=0;i<4;i++)if(power>c.surfaceLight[i].w){
            for(int j=3;j>i;j--){c.surfaceLight[j]=c.surfaceLight[j-1];c.surfaceDirection[j]=c.surfaceDirection[j-1];}
            c.surfaceDirection[i]={direction.x,direction.y,direction.z,isSun?1.f:0.f};
            c.surfaceLight[i]={rgb.x,rgb.y,rgb.z,power};break;
        }
    };
    Vec sum{},ambient{},sunContribution{};
    auto linear=[](float x){return std::isfinite(x)?std::pow(std::max(x,0.f),2.2f):0.f;};
    if(in.ambient.valid){
        const auto& a=in.ambient;
        // Six-direction average approximates illumination of the liquid volume.
        for(int axis=0;axis<3;axis++)for(float sign:{-1.f,1.f}){
            const auto& r=a.axes[axis];
            sum=sum+Vec{linear(a.translate.x+sign*r.x*a.scale),linear(a.translate.y+sign*r.y*a.scale),linear(a.translate.z+sign*r.z*a.scale)}*(1.f/6);
        }
    }
    ambient=sum;
    if(in.sun.valid){
        // Volume-average sunlight, separate from surface/cubemap highlights.
        float scale=std::max(in.sun.dimmer,0.f)*.25f*std::max(in.sun.sunlightScale,0.f);
        sum=sum+Vec{linear(in.sun.diffuse.x),linear(in.sun.diffuse.y),linear(in.sun.diffuse.z)}*scale;
    }
    sunContribution=sum-ambient;
    c.sunVolume={sunContribution.x,sunContribution.y,sunContribution.z,0};
    if(in.sun.valid){auto d=in.sun.direction;surface({-d.x,-d.y,-d.z},sunContribution*4.f,true);}
    for(unsigned n=0;n<in.lightCount;n++){
        const auto& l=in.lights[n];float radius=l.radius;if(!std::isfinite(radius)||radius<=0)continue;
        auto d=l.toBottle;
        float distance=Length(d)/radius;
        float fade=std::pow(std::max(0.f,1-distance*distance),2.2f)*std::max(l.dimmer,0.f)*std::max(l.fade,0.f);
        auto rgb=Vec{linear(l.diffuse.x),linear(l.diffuse.y),linear(l.diffuse.z)}*fade;
        sum=sum+rgb;surface({-d.x,-d.y,-d.z},rgb);
    }
    auto safe=[](float v){return std::isfinite(v)?std::clamp(v,0.f,10000.f):0.f;};
    return {safe(sum.x),safe(sum.y),safe(sum.z),0};
}
void PrepareSunShadow(Renderer& renderer,Constants& c,const BottleDrawInputs& in){
    renderer.SetSunShadow(nullptr);c.sunInfo={};
    auto pos=in.geometry->world.translate;pos.x+=in.offset.x;pos.y+=in.offset.y;pos.z+=in.offset.z;c.worldOrigin={pos.x,pos.y,pos.z,in.geometry->world.scale};
    const auto& s=in.shadow;
    if(!s.view||s.cascades<1||s.cascades>4||!s.width||!s.height)return;
    for(unsigned i=0;i<s.cascades;i++)
        for(unsigned j=0;j<16;j++)
            if(!std::isfinite(s.worldToShadow[i][j]))return;
    float* slices=&c.sunSlices.x;
    for(unsigned i=0;i<s.cascades;i++){
        std::memcpy(c.sunMatrices[i],s.worldToShadow[i].data(),sizeof(float)*16);
        c.sunBounds[i]=SunShadowBounds(s.viewport[i].data(),s.width,s.height);
        slices[i]=float(s.slice[i]);
    }
    c.sunInfo={float(s.cascades),.0001f,float(s.width),float(s.height)};
    renderer.SetSunShadow(s.view);
}
}
void ResetBottleFrames(){resetRequested=true;}
bool DrawBottle(ID3D11DeviceContext* ctx,Renderer& renderer,const BottleDrawInputs& in,const DrawCall& call){
    auto* geometry=in.geometry;const auto& drink=*in.drink;
    const double cpuStart=in.now;
    if(resetRequested.exchange(false)){
        for(auto& [k,inst]:instances)RetireOwner(inst.owner);
        instances.clear();
        for(auto& [k,lod]:distanceLods)RetireOwner(lod.owner);
        distanceLods.clear();
        drinkingSessions.clear();
        Native().ResetSceneState();
    }
    const auto& bottleWorld=geometry->world.translate;
    Vec bottle{bottleWorld.x,bottleWorld.y,bottleWorld.z};
    CleanInstances(cpuStart);
    if(!distanceLods.contains(geometry)&&distanceLods.size()>=256)EvictStalestLod();
    auto& entry=distanceLods[geometry];
    if(entry.owner.get()!=geometry){RetireOwner(entry.owner);entry.owner=RE::NiPointer<RE::BSGeometry>(geometry);entry.coldState=-1;}
    if(entry.coldState<0)entry.coldState=IsNameColdBottle(geometry)?1:0;
    const float dist=in.localEyeValid?Length(bottle-in.eye):0.f;
    entry.state.Update(in.localEyeValid?dist:-1.f,cpuStart);
    auto lod=entry.state;bool detail=lod.detailWeight>0,effects=lod.effectWeight>0;

    // Shared static fallback: no per-instance simulation beyond 768 units.
    const auto& distantBase=drink.distant;
    float pixels=1e6f;
    if(effects&&!drink.empty&&in.projection.valid&&in.localEyeValid){
        const auto& bound=geometry->worldBound;const auto& p=in.projection;
        pixels=ProjectedDiameter(bound.fRadius,Length(Vec{bound.center.x,bound.center.y,bound.center.z}-in.eye),p.frustumHeight,p.frustumWidth,p.viewportWidth,p.viewportHeight);
    }
    // Empty glass uses the near profile, not the distant constants whose
    // refraction has already been disabled by ApplyDetailDistance.
    thread_local Constants constants{};
    CopyLiveConstants(constants,effects?(drink.empty?drink.settings.base:Update(drink,geometry,in.frame,detail,pixels,dist,in.held,in.carry,lod.detailWeight,cpuStart)):distantBase);
    if(effects)ApplyDetailDistance(constants,detail);
    if(!effects||drink.empty){
        if(auto it=instances.find(geometry);it!=instances.end()){RetireOwner(it->second.owner);instances.erase(it);}
    }

    constants.trace.z*=lod.detailWeight;
    constants.padding[1]=1-lod.detailWeight;
    constants.scatter.w*=lod.detailWeight;
    constants.wetInfo.w=(entry.coldState==1&&detail)?1.f:0.f;
    FadeBubbles(constants,pixels,lod.detailWeight,in.held);
    PrepareBubbleGroups(constants);
    constants.padding[0]=1-lod.effectWeight;
    if(!effects&&!drink.empty){
        auto gravity=Normalize(Canonical(drink.settings,WorldToMeshDirection(geometry->world.rotate,{0,0,1})));
        constants.plane=entry.tilt.Get(drink.settings,gravity,drink.settings.fill);
    }
    constants.eye=IncidentLight(in,constants);
    // Read the live ordinary Effect material; external BGEM and embedded
    // NIF materials share this layout. Do not change flags or patch assets.
    const float reflectionStrength=constants.surfaceEnvironment.w;
    constants.surfaceEnvironment={0,1,0,0};
    if(in.material.effectEnvironment){
        const auto& m=in.material;
        constants.surfaceEnvironment={std::isfinite(m.strength)?std::max(m.strength,0.f):0.f,m.lightingInfluence,m.environmentTechnique?1.f:0.f,0};
        // Converted BGSM glass carries original response metadata loaded
        // once with profiles. Authored BGEM strength remains live.
        if(constants.surfaceResponse.z>.5f)constants.surfaceEnvironment.x=constants.surfaceResponse.w;
        constants.surfaceEnvironment.x*=reflectionStrength;
        constants.surfaceAlpha={std::isfinite(m.baseAlpha)?std::clamp(m.baseAlpha,0.f,1.f):1.f,m.falloff?1.f:0.f,0,0};
        auto* falloff=&constants.surfaceFalloff.x;
        for(int i=0;i<4;i++)falloff[i]=std::isfinite(m.falloffData[i])?m.falloffData[i]:(i<2?float(i):1.f);
    }
    PrepareSunShadow(renderer,constants,in);
    if(in.firstPerson&&!in.localEyeValid){constants.sunInfo={};renderer.SetSunShadow(nullptr);}
    const auto& rotation=geometry->world.rotate;
    constants.meshToWorld[0]={rotation[0].x,rotation[1].x,rotation[2].x,0};
    constants.meshToWorld[1]={rotation[0].y,rotation[1].y,rotation[2].y,0};
    constants.meshToWorld[2]={rotation[0].z,rotation[1].z,rotation[2].z,0};
    // Do not infer the viewing ray from variant-dependent Effect b2.
    // Camera draws pass the true camera. Other draws derive the exact mesh-space
    // eye from their native ModelView in VSMain (padding[2]=0).
    float scale=geometry->world.scale;
    if(in.cameraMeshEye&&std::isfinite(scale)&&std::abs(scale)>.00001f){
        auto meshEye=WorldToMeshDirection(rotation,in.eye-bottle)*(1.f/scale);
        constants.meshToWorld[0].w=meshEye.x;constants.meshToWorld[1].w=meshEye.y;constants.meshToWorld[2].w=meshEye.z;
        constants.padding[2]=1;
    }else constants.padding[2]=0;
    renderer.SetExpectedIndices(drink.indices);

    Native().BeginFrame(in.frame);Native().activeGeometry=geometry;
    bool replaced=renderer.Draw(ctx,constants,call);
    Native().activeGeometry=nullptr;
    if(replaced)return true;
    static bool firstFailure=true;if(firstFailure){firstFailure=false;REX::WARN("Unsupported bottle capture; retaining vanilla rendering.");}
    return false;
}
}
