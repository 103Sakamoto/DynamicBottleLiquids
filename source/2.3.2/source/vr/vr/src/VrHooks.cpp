#include "PCH.h"
#include "VrHooks.h"
#include "VrEngine.h"
#include "DeferredGeometryReleases.h"
#include "NativeOptics.h"
#include "FrostQueue.h"
#include "StaticLiquidExclusion.h"
#include <MinHook.h>
#include <atomic>
namespace nuka::vr {
std::uintptr_t ModuleBase(){static const auto base=reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));return base;}
bool EntryMatches(std::uintptr_t rva,std::span<const std::uint8_t> bytes){
    const auto* live=reinterpret_cast<const std::uint8_t*>(ModuleBase()+rva);
    return std::memcmp(live,bytes.data(),bytes.size())==0;
}
namespace {
constexpr std::array<std::uint8_t,11> kPreviewEntry{0x48,0x8b,0xc4,0x57,0x48,0x81,0xec,0xa0,0,0,0};
thread_local RE::NiAVObject* previewRoot=nullptr;
using PreviewRenderFn=void(*)(void*,void*);
PreviewRenderFn originalPreviewRender{};
void PreviewRender(void* renderer,void* context){
    struct Scope{RE::NiAVObject* old=previewRoot;~Scope(){previewRoot=old;}} scope;
    previewRoot=Plausible(renderer)&&Read<bool>(renderer,0x5d)?Read<RE::NiAVObject*>(renderer,0x98):nullptr;
    originalPreviewRender(renderer,context);
}
// Effect technique selection shared with the flat build: ordinary colour variants whose
// VS b2 holds WorldViewProj then ModelView (per eye in VR). Bit 29 selects a different
// raw-buffer geometry path, so it stays excluded.
constexpr std::uint32_t kRequiredTechnique=(1u<<4)|(1u<<19)|(1u<<21);
constexpr std::uint32_t kExcludedTechnique=(1u<<1)|(1u<<7)|(1u<<8)|(1u<<9)|(1u<<18)|(1u<<29);
bool Tagged(const RE::BSGeometry* g){
    if(!Plausible(g))return false;auto* name=g->name.c_str();
    return name&&std::string_view(name).starts_with("DynamicBottleLiquids:");
}
using BuilderFn=void*(*)(void* property,RE::BSGeometry* geometry,std::uint32_t mode,void* accumulator);
using AppendFn=void*(*)(void* list,void* shader,void* property,std::uint32_t technique,std::uint8_t passType,
    void* geometry,std::uint8_t lightCount,void*,void*,void*,void*);
using HdrFn=void(*)(void*,void*,void*,void*);
using DispatchFn=void(*)(void* pass,void* context);
using PrepareFn=void(*)(void* owner,std::int32_t passIndex);
using CachedDrawFn=void(*)(void* renderer,void* record,void* command);
BuilderFn originalBuilder{};DispatchFn originalDispatch{};HdrFn originalHdr{},originalHdrCompute{};
PrepareFn originalPrepare{};CachedDrawFn originalCachedDraw{};
AppendFn appendPass{};
// One entry per vtable we patched, with the functions we chain to. Some overlay layers give
// the context a heap-copied vtable and later swap or rebuild it, so tables are re-checked
// before every bottle pass. A copy made from an already patched table holds our functions;
// it chains through the most recently patched table's targets of the same context type.
struct HookedTable {
    void** table{};
    DrawCall::IndexedFn indexed{};
    DrawCall::InstancedFn instanced{};
    bool deferred{};
};
std::mutex hookTableMutex;
std::array<HookedTable,16> hookedTables{};
std::atomic<std::size_t> hookedTableCount{0},latestImmediateTable{0},latestDeferredTable{0};
std::atomic_bool hasImmediateTable{false},hasDeferredTable{false};
const HookedTable* FindTable(ID3D11DeviceContext* c){
    auto** table=*reinterpret_cast<void***>(c);
    const auto count=hookedTableCount.load(std::memory_order_acquire);
    for(std::size_t i=0;i<count;i++)if(hookedTables[i].table==table)return &hookedTables[i];
    if(c->GetType()==D3D11_DEVICE_CONTEXT_DEFERRED&&hasDeferredTable.load(std::memory_order_acquire))
        return &hookedTables[latestDeferredTable.load(std::memory_order_acquire)];
    if(hasImmediateTable.load(std::memory_order_acquire))
        return &hookedTables[latestImmediateTable.load(std::memory_order_acquire)];
    return count>0?&hookedTables[0]:nullptr;
}
std::string ModuleOf(const void* address){
    HMODULE module{};wchar_t path[MAX_PATH]{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,static_cast<LPCWSTR>(address),&module)||
        !GetModuleFileNameW(module,path,MAX_PATH))return "heap";
    return std::filesystem::path(path).filename().string();
}
// The appended pass is only safe while the hooked dispatcher intercepts it; drawn by the
// engine itself it renders the utility technique over the bottle. Stop appending if 600
// appends pass without one interception.
std::atomic_bool opticalDispatchSeen=false,appendDisabled=false;std::atomic_uint64_t appendsWithoutDispatch=0;

void* Utility(){auto* u=Global<void*>(kUtilityShaderSingleton);return Plausible(u)?u:nullptr;}
// Registers the delayed optical pass beside the supported ordinary Effect colour pass,
// exactly as the flat builder hook does, through the VR append ABI.
void* Build(void* property,RE::BSGeometry* geometry,std::uint32_t mode,void* accumulator){
    auto* list=originalBuilder(property,geometry,mode,accumulator);
    if(!list||!Tagged(geometry))return list;
    auto* utility=Utility();auto* head=Read<void*>(list,0);if(!utility||!head)return list;
    bool colour=false;unsigned links=0;
    for(void* p=head;p&&links++<128;p=Read<void*>(p,pass::next)){
        if(!Plausible(p))return list;
        const auto technique=Read<std::uint32_t>(p,pass::technique);const auto* shader=Read<void*>(p,pass::shader);
        if(shader==utility&&technique==kOpticalTechnique)return list;
        if(Read<void*>(p,pass::geometry)==geometry&&shader!=utility&&(technique&kRequiredTechnique)&&!(technique&kExcludedTechnique))colour=true;
    }
    if(!colour||links>=128||appendDisabled)return list;
    if(!opticalDispatchSeen&&++appendsWithoutDispatch>600){
        appendDisabled=true;REX::ERROR("Optical pass never reached a hooked draw route after 600 appends; optical pass registration disabled");return list;
    }
    appendPass(list,utility,property,kOpticalTechnique,kOpticalPassType,geometry,0,nullptr,nullptr,nullptr,nullptr);
    return list;
}
void Dispatch(void* p,void* context){
    if(Plausible(p)&&Tagged(Read<RE::BSGeometry*>(p,pass::geometry))){
        if(IsOwnedOpticalPass(p))opticalDispatchSeen=true;
    }
    OnPassDraw(p,context,{[](const PassDraw& d){originalDispatch(d.a,d.b);},p,context,nullptr});
}
// Keep the same strong geometry references while draws can use them. A final
// release may destroy a collision mesh, and queued render preparation / D3D11
// render passes may have no Havok allocator. Move evicted references to an
// allocator-ready game task.
using GeometryReference = RE::NiPointer<RE::BSGeometry>;
using RefReference = RE::NiPointer<RE::TESObjectREFR>;
struct RecordEntry {void* pass;GeometryReference geometry;std::uint32_t frame;};
struct PreparedRecords {
    std::mutex mutex;
    std::unordered_map<const void*,RecordEntry> records;
    DeferredGeometryReleases<GeometryReference> releases;
    DeferredGeometryReleases<RefReference> refReleases;
    bool taskQueued = false;
};
// F4SE keeps hooks installed for process lifetime. CRT shutdown may run after
// Havok shutdown, so it cannot destroy references still owned by the cache.
PreparedRecords& prepared = *new PreparedRecords;
std::atomic<std::size_t> recordCount{0};
std::atomic_uint activeCachedDraws{0};
std::atomic_bool geometryReleasePending{false};

void RetireGeometryLocked(GeometryReference& geometry)
{
    if (prepared.releases.Retire(geometry)) {
        geometryReleasePending.store(true, std::memory_order_relaxed);
    }
}

void RetireRefLocked(RefReference& ref)
{
    if (prepared.refReleases.Retire(ref)) {
        geometryReleasePending.store(true, std::memory_order_relaxed);
    }
}

void ReleaseRetiredGeometry()
{
    const auto slot = Global<DWORD>(kHavokRouterTlsSlot);
    const auto* router = (slot != 0 && slot != TLS_OUT_OF_INDEXES) ? TlsGetValue(slot) : nullptr;
    const bool allocatorReady = Plausible(router) &&
        Plausible(Read<const void*>(router, kHavokHeapAllocator));
    std::vector<GeometryReference> geometries;
    std::vector<RefReference> refs;
    {
        std::lock_guard lock(prepared.mutex);
        const bool canRelease = allocatorReady && activeCachedDraws.load(std::memory_order_acquire) == 0;
        geometries = prepared.releases.Take(canRelease);
        refs = prepared.refReleases.Take(canRelease);
    }
    geometries.clear();
    refs.clear();
    {
        std::lock_guard lock(prepared.mutex);
        prepared.taskQueued = false;
        const bool moreGeom = prepared.releases.FinishTask();
        const bool moreRef = prepared.refReleases.FinishTask();
        geometryReleasePending.store(moreGeom || moreRef, std::memory_order_relaxed);
    }

    if (!allocatorReady) {
        static std::atomic_flag reported;
        if (!reported.test_and_set()) {
            REX::WARN("VR render cache: Havok unavailable on game task; geometry release deferred");
        }
    }
}

// Submit at most one task per frame, after cached draws. Preparation workers
// only transfer references and never wait for the F4SE task queue.
void ScheduleGeometryRelease()
{
    if (!geometryReleasePending.load(std::memory_order_relaxed)) return;
    auto* tasks = F4SE::GetTaskInterface();
    if (!tasks) return;
    bool queue = false;
    {
        std::lock_guard lock(prepared.mutex);
        const auto frame = Global<std::uint32_t>(kRenderFrameCounter);
        static std::uint32_t lastScheduled = ~0u;
        if (lastScheduled != frame && !prepared.taskQueued &&
            (!prepared.releases.Empty() || !prepared.refReleases.Empty())) {
            lastScheduled = frame;
            prepared.taskQueued = true;
            queue = true;
        }
    }
    if (queue) tasks->AddTask(ReleaseRetiredGeometry);
}

void Prepare(void* owner,std::int32_t index){
    originalPrepare(owner,index);
    auto* passes=Plausible(owner)?Read<void* const*>(owner,kOwnerPasses):nullptr;
    auto* p=Plausible(passes)&&index>=0?passes[index]:nullptr;if(!Plausible(p))return;
    auto* record=Read<void*>(p,pass::preparedRecord);if(!record)return;
    auto* geometry=Read<RE::BSGeometry*>(p,pass::geometry);
    const char* name=Plausible(geometry)?geometry->name.c_str():nullptr;
    const bool tagged=Tagged(geometry)||(name&&(IsOppressorLiquidName(name)||std::string_view(name)=="DesSSSSClassicBottleIceCold"));
    if(!tagged&&recordCount.load(std::memory_order_relaxed)==0)return;
    std::lock_guard lock(prepared.mutex);
    auto& records = prepared.records;
    const auto frame = Global<std::uint32_t>(kRenderFrameCounter);
    if(tagged){
        if(!records.contains(record)&&records.size()>=1024){
            std::erase_if(records,[&](auto& e){
                if(frame-e.second.frame<=300)return false;
                RetireGeometryLocked(e.second.geometry);
                return true;
            });
            if(records.size()>=1024){
                auto oldest=records.begin();
                for(auto it=records.begin();it!=records.end();++it)
                    if(frame-it->second.frame>frame-oldest->second.frame)oldest=it;
                RetireGeometryLocked(oldest->second.geometry);
                records.erase(oldest);
            }
        }
        auto& entry=records[record];entry.pass=p;
        if(entry.geometry.get()!=geometry){
            RetireGeometryLocked(entry.geometry);
            entry.geometry=GeometryReference(geometry);
        }
        entry.frame=frame;
    }else if(auto entry=records.find(record);entry!=records.end()){
        RetireGeometryLocked(entry->second.geometry);
        records.erase(entry);
    }
    recordCount=records.size();
}
void CachedDraw(void* renderer,void* record,void* command){
    void* p=nullptr;
    if(recordCount.load(std::memory_order_relaxed)){
        std::lock_guard lock(prepared.mutex);
        auto& records=prepared.records;
        const auto frame=Global<std::uint32_t>(kRenderFrameCounter);
        static std::uint32_t pruned=~0u;
        if(pruned!=frame){
            pruned=frame;
            std::erase_if(records,[&](auto& e){
                if(frame-e.second.frame<=300)return false;
                RetireGeometryLocked(e.second.geometry);
                return true;
            });
            recordCount=records.size();
        }
        if(auto i=records.find(record);i!=records.end()){
            // The pass must still own this record and draw the geometry it was mapped with.
            if(Plausible(i->second.pass)&&Read<void*>(i->second.pass,pass::preparedRecord)==record&&Read<RE::BSGeometry*>(i->second.pass,pass::geometry)==i->second.geometry.get()){
                p=i->second.pass;i->second.frame=frame;
            }else{
                RetireGeometryLocked(i->second.geometry);
                records.erase(i);recordCount=records.size();
            }
        }
        if(p)activeCachedDraws.fetch_add(1,std::memory_order_relaxed);
    }
    struct CachedDrawScope {
        bool active;
        ~CachedDrawScope(){if(active)activeCachedDraws.fetch_sub(1,std::memory_order_acq_rel);}
    } scope{p!=nullptr};
    if(!p){originalCachedDraw(renderer,record,command);return;}
    if(IsOwnedOpticalPass(p))opticalDispatchSeen=true;
    OnPassDraw(p,nullptr,{[](const PassDraw& d){originalCachedDraw(d.a,d.b,d.c);},renderer,record,command});
}
void ComposeBeforeHdr(){ScheduleGeometryRelease();ComposeBeforeHdrLocked();}
void Hdr(void* self,void* input,void* output,void* parameters){ComposeBeforeHdr();originalHdr(self,input,output,parameters);}
void HdrCompute(void* self,void* input,void* output,void* parameters){ComposeBeforeHdr();originalHdrCompute(self,input,output,parameters);}

void STDMETHODCALLTYPE DrawIndexed(ID3D11DeviceContext* c,UINT count,UINT start,INT base){
    if(const auto* t=FindTable(c);t&&t->indexed)OnIndexedDraw(c,DrawCall::Indexed(t->indexed,count,start,base));
}
void STDMETHODCALLTYPE DrawIndexedInstanced(ID3D11DeviceContext* c,UINT count,UINT instances,UINT start,INT base,UINT firstInstance){
    if(const auto* t=FindTable(c);t&&t->instanced)OnIndexedDraw(c,DrawCall::Instanced(t->instanced,count,instances,start,base,firstInstance));
}
struct Target {const char* name;std::uintptr_t rva;std::span<const std::uint8_t> bytes;void* detour;void** original;};
}
bool IsOwnedOpticalPass(const void* p){
    auto* utility=Utility();
    return utility&&Plausible(p)&&Read<void*>(p,pass::shader)==utility&&
        Read<std::uint32_t>(p,pass::technique)==kOpticalTechnique&&Tagged(Read<RE::BSGeometry*>(p,pass::geometry));
}
bool InstallEngineHooks(){
    const Target targets[]{
        {"Effect pass builder",kEffectPassBuilder,kEffectPassBuilderBytes,reinterpret_cast<void*>(&Build),reinterpret_cast<void**>(&originalBuilder)},
        {"geometry draw dispatcher",kDrawDispatcher,kDrawDispatcherBytes,reinterpret_cast<void*>(&Dispatch),reinterpret_cast<void**>(&originalDispatch)},
        {"HDR render",kHdrRender,kHdrRenderBytes,reinterpret_cast<void*>(&Hdr),reinterpret_cast<void**>(&originalHdr)},
        {"HDR compute render",kHdrComputeRender,kHdrComputeRenderBytes,reinterpret_cast<void*>(&HdrCompute),reinterpret_cast<void**>(&originalHdrCompute)},
        {"inventory preview render",0x00b02e30,kPreviewEntry,reinterpret_cast<void*>(&PreviewRender),reinterpret_cast<void**>(&originalPreviewRender)},
        {"render pass preparation",kPreparePass,kPreparePassBytes,reinterpret_cast<void*>(&Prepare),reinterpret_cast<void**>(&originalPrepare)},
        {"cached record draw",kCachedDraw,kCachedDrawBytes,reinterpret_cast<void*>(&CachedDraw),reinterpret_cast<void**>(&originalCachedDraw)},
    };
    // Verify every target before touching any of them; no partial installation.
    bool ready=EntryMatches(kAppendPass,kAppendPassBytes);
    if(!ready)REX::ERROR("Render pass append at RVA {:#x} does not match Fallout4VR 1.2.72; hooks not installed",kAppendPass);
    if(!EntryMatches(kHavokFreeBlock,kHavokFreeBlockBytes)){
        ready=false;
        REX::ERROR("Havok allocator lookup does not match Fallout4VR 1.2.72; hooks not installed");
    }
    for(const auto& t:targets)if(!EntryMatches(t.rva,t.bytes)){ready=false;REX::ERROR("{} at RVA {:#x} does not match Fallout4VR 1.2.72 (patched by another mod?); hooks not installed",t.name,t.rva);}
    if(!ready)return false;
    appendPass=reinterpret_cast<AppendFn>(ModuleBase()+kAppendPass);
    std::vector<void*> created;
    for(const auto& t:targets){
        auto* address=reinterpret_cast<void*>(ModuleBase()+t.rva);
        if(MH_CreateHook(address,t.detour,t.original)!=MH_OK){
            REX::ERROR("Cannot create {} hook",t.name);for(auto* a:created)MH_RemoveHook(a);return false;
        }
        created.push_back(address);
    }
    for(auto* a:created)if(MH_EnableHook(a)!=MH_OK){
        REX::ERROR("Cannot enable engine hooks");for(auto* b:created){MH_DisableHook(b);MH_RemoveHook(b);}return false;
    }
    return true;
}
bool IsPreviewGeometry(const void* geometry){
    if(!previewRoot||!Plausible(geometry))return false;
    auto* node=static_cast<const RE::NiAVObject*>(geometry);
    for(unsigned i=0;node&&i<128;++i,node=node->parent)if(node==previewRoot)return true;
    return false;
}
bool HookContextDraws(ID3D11DeviceContext* context){
    if(!Plausible(context))return false;
    auto** table=*reinterpret_cast<void***>(context);if(!Plausible(table))return false;
    auto* ourIndexed=reinterpret_cast<void*>(&DrawIndexed);auto* ourInstanced=reinterpret_cast<void*>(&DrawIndexedInstanced);
    if(table[12]==ourIndexed&&table[20]==ourInstanced)return true;
    std::lock_guard lock(hookTableMutex);
    if(table[12]==ourIndexed&&table[20]==ourInstanced)return true;
    const auto count=hookedTableCount.load(std::memory_order_relaxed);
    const bool isDeferred=context->GetType()==D3D11_DEVICE_CONTEXT_DEFERRED;
    std::size_t slot=count;
    for(std::size_t i=0;i<count;i++)if(hookedTables[i].table==table){slot=i;break;}
    const bool isNew=slot==count;
    if(isNew&&count>=hookedTables.size()){
        static bool reported=false;if(!reported){reported=true;REX::ERROR("D3D11 context vtable keeps changing; stopped re-hooking after {} tables",hookedTables.size());}
        return false;
    }
    // Validate targets in local variables before publishing the slot so readers
    // never observe a partially initialized or null-pointer table entry.
    DrawCall::IndexedFn indexed=isNew?nullptr:hookedTables[slot].indexed;
    DrawCall::InstancedFn instanced=isNew?nullptr:hookedTables[slot].instanced;
    if(table[12]!=ourIndexed)indexed=reinterpret_cast<DrawCall::IndexedFn>(table[12]);
    if(table[20]!=ourInstanced)instanced=reinterpret_cast<DrawCall::InstancedFn>(table[20]);
    if(!indexed||!instanced)return false;
    DWORD old{};
    if(!VirtualProtect(&table[12],sizeof(void*)*9,PAGE_READWRITE,&old))return false;
    hookedTables[slot]={table,indexed,instanced,isDeferred};
    if(isNew)hookedTableCount.store(count+1,std::memory_order_release);
    if(isDeferred){latestDeferredTable.store(slot,std::memory_order_release);hasDeferredTable.store(true,std::memory_order_release);}
    else{latestImmediateTable.store(slot,std::memory_order_release);hasImmediateTable.store(true,std::memory_order_release);}
    table[12]=ourIndexed;table[20]=ourInstanced;
    DWORD restored{};VirtualProtect(&table[12],sizeof(void*)*9,old,&restored);
    FlushInstructionCache(GetCurrentProcess(),&table[12],sizeof(void*)*9);
    static std::size_t reported=0;
    const auto published=hookedTableCount.load(std::memory_order_relaxed);
    if(published>reported){reported=published;
        REX::INFO("Hooked draw calls of a {} D3D11 context: vtable {:#x} ({}), chaining to {} / {}",
            isDeferred?"deferred":"immediate",reinterpret_cast<std::uintptr_t>(table),ModuleOf(table),
            ModuleOf(reinterpret_cast<void*>(indexed)),ModuleOf(reinterpret_cast<void*>(instanced)));
    }else{
        static bool reportedRestore=false;
        if(!reportedRestore){reportedRestore=true;REX::INFO("Another layer restored the D3D11 context draw slots; they are re-hooked before each bottle pass");}
    }
    return true;
}
void DeferGeometryRelease(RE::NiPointer<RE::BSGeometry>& geometry){
    if(!geometry)return;
    std::lock_guard lock(prepared.mutex);
    RetireGeometryLocked(geometry);
}
void DeferRefRelease(RE::NiPointer<RE::TESObjectREFR>& ref){
    if(!ref)return;
    std::lock_guard lock(prepared.mutex);
    RetireRefLocked(ref);
}
void ResetPreparedRecords(){
    {
        std::lock_guard lock(prepared.mutex);
        for(auto& [key,entry]:prepared.records)RetireGeometryLocked(entry.geometry);
        prepared.records.clear();
        recordCount.store(0,std::memory_order_relaxed);
    }
    ScheduleGeometryRelease();
}
}


