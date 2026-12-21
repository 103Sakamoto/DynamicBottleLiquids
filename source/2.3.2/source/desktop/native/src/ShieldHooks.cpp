#include "PCH.h"
#include "ShieldHooks.h"
#include "GodrayShield.h"
#include "Performance.h"
#include "DrawEntryRoutes.h"
#include <optional>
#include <RE/B/BSGraphics.h>
#include <MinHook.h>
namespace nuka {
namespace {
using ApplyFn=int(*)(void*,ID3D11DeviceContext*,ID3D11RenderTargetView*,ID3D11ShaderResourceView*,const void*,int,float,ID3D11BlendState*);
using DrawFn=void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*,UINT,UINT);
ApplyFn originalApply=nullptr;
DrawEntryRoutes<DrawFn> drawRoutes;
ID3D11DeviceContext* immediate=nullptr;
ShieldDirect direct;
bool directAvailable=false;
struct RouteRetry {
    std::optional<unsigned> lastMiss;
    bool Ready(unsigned frame)const{return !lastMiss||frame-*lastMiss>=120;}
};
std::array<RouteRetry,16> retries;
void* failedEntry=nullptr;
RouteRetry failedInstall;
struct Application {
    ID3D11DeviceContext* context;
    ID3D11RenderTargetView* output;
    bool prepared=false,handled=false;
    unsigned draws=0;
    const void* lastTarget=nullptr;
};
thread_local Application* current=nullptr;
bool Prepare(ID3D11DeviceContext* c,ID3D11RenderTargetView* target,bool copy){
    NativeTiming timing(c,4);
    return Shield().Before(c,target,copy);
}
void Draw(DrawFn originalDraw,ID3D11DeviceContext* c,UINT count,UINT start){
    auto* a=current;
    if(!a||a->handled||c!=a->context){originalDraw(c,count,start);return;}
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target;c->OMGetRenderTargets(1,&target,nullptr);
    ++a->draws;
    a->lastTarget=target.Get();
    if(target.Get()!=a->output){originalDraw(c,count,start);return;}
    a->handled=true;
    bool supported=count==3&&start==0&&direct.Matches(c);
    try{
        // Unsupported SDK states need a fresh background AFTER SDK resolve,
        // as in Test 3's copy/restore fallback.
        if(!a->prepared||!supported)a->prepared=Prepare(c,a->output,!supported);
    }catch(const std::exception& e){Shield().Cancel();a->prepared=false;REX::WARN("Shield preparation failed: {}",e.what());}
    if(supported&&a->prepared){
        NativeTiming timing(c,4);
        direct.Draw(c,Shield().MaskView(),Shield().Bounds(),originalDraw);
        Shield().Cancel();a->prepared=false;
        static bool logged=false;if(!logged){logged=true;REX::INFO("Shield: fixed-early mask and audited direct SDK application active; no scene copy/restore.");}
    }else{
        if(!supported){
            static unsigned reports=0;
            if(reports++<4)REX::INFO("God-ray shield: SDK draw outside audited fast path, count={} start={}; using copy/restore",count,start);
        }
        originalDraw(c,count,start);
    }
}
template<std::size_t Slot> void STDMETHODCALLTYPE RoutedDraw(ID3D11DeviceContext* c,UINT count,UINT start){
    drawRoutes.Invoke(Slot,Draw,c,count,start);
}
template<std::size_t... Slots>
constexpr auto RouteThunks(std::index_sequence<Slots...>){return std::array<DrawFn,sizeof...(Slots)>{&RoutedDraw<Slots>...};}
void* DrawEntry(ID3D11DeviceContext* context){return (*reinterpret_cast<void***>(context))[13];}

std::optional<std::size_t> EnsureDrawEntry(void* target){
    if(!target)return {};
    for(std::size_t i=0;i<drawRoutes.count;++i)if(drawRoutes.entries[i].target==target)return i;
    if(drawRoutes.count==drawRoutes.entries.size())return {};
    static constexpr auto thunks=RouteThunks(std::make_index_sequence<16>{});
    const auto slot=drawRoutes.count;
    auto& entry=drawRoutes.entries[slot];
    const auto created=MH_CreateHook(target,reinterpret_cast<void*>(thunks[slot]),reinterpret_cast<void**>(&entry.next));
    if(created!=MH_OK)return {};
    entry.target=target;
    if(MH_EnableHook(target)!=MH_OK){MH_RemoveHook(target);entry={};return {};}
    ++drawRoutes.count;
    REX::INFO("God-ray shield: Draw route {} installed at {}",slot,target);
    return slot;
}

int Apply(void* library,ID3D11DeviceContext* c,ID3D11RenderTargetView* target,ID3D11ShaderResourceView* depth,const void* post,int quality,float factor,ID3D11BlendState* blend){
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> bound;if(!target)c->OMGetRenderTargets(1,&bound,nullptr);
    auto* output=target?target:bound.Get();
    if(current)return originalApply(library,c,target,depth,post,quality,factor,blend);
    const unsigned frame=RE::BSGraphics::State::GetSingleton()->frameCount;
    Shield().BeginFrame(frame);
    bool prepared=false;
    void* entry=nullptr;
    std::optional<std::size_t> slot;
    if(Shield().Captured()){
        if(directAvailable&&c==immediate&&output&&direct.Observed()){
            entry=DrawEntry(c);
            if(entry!=failedEntry||failedInstall.Ready(frame)){
                slot=EnsureDrawEntry(entry);
                if(!slot){
                    failedEntry=entry;
                    failedInstall.lastMiss=frame;
                    static unsigned reports=0;
                    if(reports++<8)REX::WARN("God-ray shield: could not route Draw entry={}, output={}; using copy/restore",entry,static_cast<void*>(output));
                }else if(!retries[*slot].Ready(frame))slot.reset();
            }
        }
        try{prepared=Prepare(c,output,!slot);}catch(const std::exception& e){Shield().Cancel();REX::WARN("Shield early preparation failed: {}",e.what());}
    }
    Application application{c,output,prepared};
    const int result=[&]{
        struct Scope {Application* previous=current;~Scope(){current=previous;}} scope;
        if(slot)current=&application;
        return originalApply(library,c,target,depth,post,quality,factor,blend);
    }();
    if(slot){
        prepared=application.prepared;
        if(!application.handled){
            Shield().Cancel();
            prepared=false;
            retries[*slot].lastMiss=frame;
            static unsigned reports=0;
            if(reports++<8){
                Microsoft::WRL::ComPtr<ID3D11RenderTargetView> boundAfter;
                c->OMGetRenderTargets(1,&boundAfter,nullptr);
                REX::WARN("God-ray shield: missed final SDK draw frame={} Draw before={} after={} expected output={} last observed target={} bound after={} routed draws={} SDK status={}; retry after 120 frames",
                    frame,entry,DrawEntry(c),static_cast<void*>(output),application.lastTarget,static_cast<void*>(boundAfter.Get()),application.draws,result);
            }
        }
    }
    try{if(result==0&&prepared){NativeTiming timing(c,4);Shield().After(c,output);}else Shield().Cancel();}
    catch(const std::exception& e){Shield().Cancel();REX::WARN("Shield fallback restore failed: {}",e.what());}
    return result;
}
}
void InitializeShield(ID3D11Device* device,ID3D11DeviceContext* context,const std::filesystem::path& path){
    Shield().Initialize(device,path);
    auto module=GetModuleHandleW(L"GFSDK_GodraysLib.x64.dll");
    auto* apply=module?GetProcAddress(module,"?GFSDK_GodraysLib_ApplyLighting@@YA?AW4GFSDK_GodraysLib_Status@@PEAUGFSDK_GodraysLib_Ctx@@PEAUID3D11DeviceContext@@PEAUID3D11RenderTargetView@@PEAUID3D11ShaderResourceView@@PEBUGFSDK_GodraysLib_PostProcessDesc@@W4GFSDK_GodraysLib_UpsampleQuality@@MPEAUID3D11BlendState@@@Z"):nullptr;
    if(!apply)throw std::runtime_error("Shield ApplyLighting export unavailable");
    auto* entry=reinterpret_cast<void*>(apply);
    if(MH_CreateHook(entry,reinterpret_cast<void*>(&Apply),reinterpret_cast<void**>(&originalApply))!=MH_OK)
        throw std::runtime_error("Shield ApplyLighting hook failed");
    if(MH_EnableHook(entry)!=MH_OK){
        MH_RemoveHook(entry);
        originalApply=nullptr;
        throw std::runtime_error("Shield ApplyLighting hook enable failed");
    }
    Shield().enabled=true;immediate=context;
    directAvailable=direct.Initialize(device,path);
    REX::INFO("Shield initialized: direct shader available={}, per-entry Draw routing",directAvailable);
}
}
